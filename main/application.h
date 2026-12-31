#ifndef _APPLICATION_H_
#define _APPLICATION_H_

#include <atomic>
#include <freertos/FreeRTOS.h>
#include <freertos/event_groups.h>
#include <freertos/task.h>
#include <esp_timer.h>

#include <string>
#include <mutex>
#include <deque>
#include <memory>
#include <functional>
#include <cstdint>
#include <vector>

#include "protocol.h"
#include "ota.h"
#include "audio_service.h"
#include "device_state.h"
#include "device_state_machine.h"
#include "notify/notify_player.h"

// Main event bits
#define MAIN_EVENT_SCHEDULE             (1 << 0)
#define MAIN_EVENT_SEND_AUDIO           (1 << 1)
#define MAIN_EVENT_WAKE_WORD_DETECTED   (1 << 2)
#define MAIN_EVENT_VAD_CHANGE           (1 << 3)
#define MAIN_EVENT_ERROR                (1 << 4)
#define MAIN_EVENT_ACTIVATION_DONE      (1 << 5)
#define MAIN_EVENT_CLOCK_TICK           (1 << 6)
#define MAIN_EVENT_NETWORK_CONNECTED    (1 << 7)
#define MAIN_EVENT_NETWORK_DISCONNECTED (1 << 8)
#define MAIN_EVENT_TOGGLE_CHAT          (1 << 9)
#define MAIN_EVENT_START_LISTENING      (1 << 10)
#define MAIN_EVENT_STOP_LISTENING       (1 << 11)
#define MAIN_EVENT_STATE_CHANGED        (1 << 12)
#define MAIN_EVENT_PLAYBACK_DRAINED     (1 << 13)
#define MAIN_EVENT_STARTUP_HINT_TIMEOUT (1 << 14)
#define MAIN_EVENT_PROTOCOL_PENDING (1 << 15)

enum AecMode {
    kAecOff,
    kAecOnDeviceSide,
    kAecOnServerSide,
};

class Application {
public:
    static Application& GetInstance() {
        static Application instance;
        return instance;
    }
    // Delete copy constructor and assignment operator
    Application(const Application&) = delete;
    Application& operator=(const Application&) = delete;

    /**
     * Initialize the application
     * This sets up display, audio, network callbacks, etc.
     * Network connection starts asynchronously.
     */
    void Initialize();

    /**
     * Run the main event loop
     * This function runs in the main task and never returns.
     * It handles all events including network, state changes, and user interactions.
     */
    void Run();

    DeviceState GetDeviceState() const { return state_machine_.GetState(); }
    bool IsVoiceDetected() const { return audio_service_.IsVoiceDetected(); }
    
    /**
     * Request state transition
     * Returns true if transition was successful
     */
    bool SetDeviceState(DeviceState state);

    /**
     * Schedule a callback to be executed in the main task
     */
    void Schedule(std::function<void()>&& callback);
    void NotifyProtocolPending() { xEventGroupSetBits(event_group_, MAIN_EVENT_PROTOCOL_PENDING); }

    /**
     * Alert with status, message, emotion and optional sound
     */
    void Alert(const char* status, const char* message, const char* emotion = "", const std::string_view& sound = "");
    void DismissAlert();

    void AbortSpeaking(AbortReason reason);

    /**
     * Toggle chat state (event-based, thread-safe)
     * Sends MAIN_EVENT_TOGGLE_CHAT to be handled in Run()
     */
    void ToggleChatState();

    /**
     * Start listening (event-based, thread-safe)
     * Sends MAIN_EVENT_START_LISTENING to be handled in Run()
     */
    void StartListening();

    /**
     * Stop listening (event-based, thread-safe)
     * Sends MAIN_EVENT_STOP_LISTENING to be handled in Run()
     */
    void StopListening();

    void Reboot();
    void WakeWordInvoke(const std::string& wake_word);
    bool UpgradeFirmware(const std::string& url, const std::string& version = "");
    bool CanEnterSleepMode();
    void SendMcpMessage(const std::string& payload);
    /**
     * Mini Taco: open the line to the server while idle, without listening, so cards, settings and a restart
     * can reach the device between questions. Does nothing unless the device is idle and the line is closed.
     * A failure is silent; call it again later.
     */
    void StayConnected();
    // Mini Taco: the last few tries to open the line to the server all failed.
    bool LineFailing() const { return stay_backoff_ms_ >= 20000; }
    // Mini Taco: the line to the server is open now. Main task only.
    bool LineOpen() const { return protocol_ && protocol_->IsAudioChannelOpened(); }
    /** Mini Taco: close an idle line, so the device may dim and switch itself off on battery. */
    void RestWhenIdle();
    /**
     * Mini Taco: "ears off". While muted the device never listens: every way into the listening state ends in
     * idle instead, a question being heard is ended, and the audio service keeps the microphone shut.
     * Speaking, sounds, and everything else go on as before. Any task.
     */
    void SetMicMuted(bool muted);
    bool MicMuted() const { return mic_muted_.load(); }
    /**
     * Mini Taco: the follow-up window. After an answer the Mini may open its microphone by itself for a few
     * seconds. The board decides (mini_follow_logic.h); this is the part that needs the line and the microphone.
     *   start: "tts start" arrived. allowed is false when it said "followup": false. Main task.
     *   end:   "tts stop" arrived and the device is back at idle. packets is how many packets of sound the answer
     *          held, and aborted says the child stopped it. asked is false when the "tts stop" said
     *          "followup": false: the answer did not end with a question, so no window opens. Main task, after
     *          the idle state has been shown.
     */
    struct SpeechHooks {
        std::function<void(bool allowed)> start;
        std::function<void(int packets, bool aborted, bool asked)> end;
    };
    void SetSpeechHooks(SpeechHooks hooks) { speech_hooks_ = std::move(hooks); }
    // Main task. Opens the microphone for a follow-up: listening, with "followup": true on the listen start, once
    // the speaker has finished. Only from idle with the line open. False when it did not start.
    bool StartFollowUp();
    // Any task. A tap or a button during a follow-up makes it an ordinary question: the server hears
    // "listen stop" and a plain "listen start", and the microphone stays open.
    void PromoteFollowUp();
    // Any task. A follow-up is in hand, and its "listen start" has been sent with the microphone opened.
    bool FollowUpActive() const { return followup_.load(); }
    bool FollowUpMicOpen() const { return followup_open_.load(); }
    // Any task. How many 60 ms frames of microphone sound have really been captured since that moment. The
    // listening mark is lit from this, so it shows only while the microphone is recording.
    uint32_t FollowUpFrames() const {
        return followup_open_.load() ? audio_service_.captured_frames() - followup_frames_at_open_.load() : 0;
    }
    /**
     * Mini Taco: voice interrupt. On a board with an echo reference the microphone can stay open while Taco talks,
     * with the echo canceller on. The cleaned sound is shown to the board and sent nowhere. When the board says a
     * child is talking, the answer stops ("abort"), the Mini listens ("listen start" with "interrupt": true), and
     * the last moments of sound are sent first so the first word is whole. A board that sets no hooks is unchanged.
     *   may:   "tts start" arrived. answer is false when it said "followup": false or "interrupt": false. True: this
     *          speech may be stopped by voice. Main task.
     *   hear:  one frame of cleaned microphone sound while Taco talks. True: a child is talking. Audio task.
     *   fired: Taco was stopped and the Mini is listening. Main task.
     *   keep_packets: how many 60 ms packets from before the decision are sent to the server.
     */
    struct BargeHooks {
        std::function<bool(bool answer)> may;
        std::function<bool(const int16_t* pcm, size_t samples, bool vad)> hear;
        std::function<void()> fired;
        size_t keep_packets = 10;
    };
    void SetBargeHooks(BargeHooks hooks) { barge_hooks_ = std::move(hooks); }
    // Any task. The microphone is open under the echo canceller while Taco talks.
    bool BargeArmed() const { return barge_armed_.load(); }
    /**
     * Mini Taco: a live walkie-talkie call, both ways at once. While on, the microphone stays open under the echo
     * canceller for as long as the friend's voice is playing ("tts start" to "tts stop", which the server holds
     * open for the whole call), and its sound is sent as it comes. Any task. SetLiveMuted(true) keeps the
     * microphone's sound from being sent.
     */
    void SetLiveCall(bool on);
    void SetLiveMuted(bool muted) { live_muted_ = muted; }
    bool LiveCall() const { return live_call_.load(); }
    void RegisterMcpBroadcastCallback(std::function<void(const std::string&)> callback);
    void SetAecMode(AecMode mode);
    AecMode GetAecMode() const { return aec_mode_; }
    void PlaySound(const std::string_view& sound);
    AudioService& GetAudioService() { return audio_service_; }
    /**
     * Mini Taco: the listening just ended. Main task. heard: the voice detector heard a voice while it lasted.
     * followup: it was a follow-up window. by_server: the server ended it (its thinking face arrived while the
     * device was still listening), not the device. Called once for each listening that ends one of those two ways.
     */
    void SetListenEndHook(std::function<void(bool heard, bool followup, bool by_server)> hook) { listen_end_hook_ = std::move(hook); }
    /**
     * Mini Taco, without Wi-Fi or without the server (boards/waveshare/mini_common/mini_offline_logic.h).
     * ServerUnreachable: the first call to the server after a start has failed and has not yet worked.
     * SetClockAlways: the status line shows the time in the starting and activating states too.
     * SetOfflineRest: those two states count as rest for the power timer, so a device on battery that never got
     * online still switches itself off. SetHoldUpdates: a program or picture update that the first server call
     * offers waits while this is on (a game or a timer is on the screen). All any task.
     */
    bool ServerUnreachable() const { return server_unreachable_.load(); }
    void SetClockAlways(bool on) { clock_always_ = on; }
    bool ClockAlways() const { return clock_always_.load(); }
    void SetOfflineRest(bool on) { offline_rest_ = on; }
    void SetHoldUpdates(bool on) { hold_updates_ = on; }
    
    /**
     * Reset protocol resources (thread-safe)
     * Can be called from any task to release resources allocated after network connected
     * This includes closing audio channel, resetting protocol and ota objects
     */
    void ResetProtocol();

private:
    Application();
    ~Application();

    std::mutex mutex_;
    std::deque<std::function<void()>> main_tasks_;
    std::unique_ptr<Protocol> protocol_;
    EventGroupHandle_t event_group_ = nullptr;
    esp_timer_handle_t clock_timer_handle_ = nullptr;
    esp_timer_handle_t startup_wake_word_hint_timer_ = nullptr;
    DeviceStateMachine state_machine_;
    ListeningMode listening_mode_ = kListeningModeAutoStop;
    // Mini Taco: StayConnected's own bookkeeping.
    std::atomic<bool> stay_pending_{false};
    std::atomic<int64_t> stay_next_try_ms_{0};
    int64_t stay_backoff_ms_ = 0;
    // Mini Taco: "ears off".
    std::atomic<bool> mic_muted_{false};
    // Mini Taco: the follow-up window. followup_: the listening that is starting or running was opened by the
    // device itself. followup_open_: its "listen start" has been sent. speech_packets_: sound packets since the
    // last "tts start".
    SpeechHooks speech_hooks_;
    std::atomic<bool> followup_{false};
    std::atomic<bool> followup_open_{false};
    std::atomic<uint32_t> followup_frames_at_open_{0};
    std::atomic<int> speech_packets_{0};
    // Mini Taco: voice interrupt and live calls. barge_want_: the board allowed it for the speech that is starting.
    // barge_armed_: the microphone is open and being looked at. mini_aec_on_: this code switched the echo
    // canceller on, and switches it off again at rest.
    BargeHooks barge_hooks_;
    bool barge_want_ = false;
    bool mini_aec_on_ = false;
    // The microphone was left running through an answer, so the listening state that follows does not open it and
    // must send its own "listen start" (a button held while he talks).
    bool mic_kept_open_ = false;
    std::atomic<bool> barge_armed_{false};
    std::atomic<bool> barge_fired_{false};
    std::atomic<bool> live_call_{false};
    std::atomic<bool> live_muted_{false};
    // Mini Taco: the stored "hmm". listen_heard_: a voice was detected in the listening now under way.
    // listen_end_told_: the board has been told this listening ended (main task).
    std::function<void(bool heard, bool followup, bool by_server)> listen_end_hook_;
    std::atomic<bool> listen_heard_{false};
    bool listen_end_told_ = true;
    // Mini Taco: offline.
    std::atomic<bool> server_unreachable_{false};
    std::atomic<bool> clock_always_{false};
    std::atomic<bool> offline_rest_{false};
    std::atomic<bool> hold_updates_{false};
    void FireBarge();
    AecMode aec_mode_ = kAecOff;
    std::string last_error_message_;
    std::string startup_wake_word_hint_message_;
    AudioService audio_service_;
    NotifyPlayer notify_player_;
    uint32_t notification_playback_id_ = 0;
    std::unique_ptr<Ota> ota_;

    std::function<void(const std::string&)> mcp_broadcast_callback_;

    bool has_server_time_ = false;
    bool startup_completed_ = false;
    bool pending_startup_wake_word_hint_ = false;
    bool aborted_ = false;
    bool assets_version_checked_ = false;
    bool assets_download_tried_ = false;  // Mini Taco: one try at new pictures for each start
    bool play_popup_on_listening_ = false;  // Flag to play popup sound after state changes to listening
    bool pending_listening_start_ = false;  // Waiting for playback to drain before starting listening (auto mode)
    int clock_ticks_ = 0;
    TaskHandle_t activation_task_handle_ = nullptr;


    // Event handlers
    void HandleStateChangedEvent();
    void HandleToggleChatEvent();
    void HandleStartListeningEvent();
    void HandleStopListeningEvent();
    void HandleNetworkConnectedEvent();
    void HandleNetworkDisconnectedEvent();
    void HandleActivationDoneEvent();
    void HandleWakeWordDetectedEvent();
    void ContinueOpenAudioChannel(ListeningMode mode);
    void BeginWakeWordInvoke(const std::string& wake_word);
    void ContinueWakeWordInvoke(const std::string& wake_word);
    void StartListeningAudio();
    void ConfigureWakeWordForListening();
    void ShowStartupWakeWordHint();
    void HideStartupWakeWordHint();
    void StartNotification(std::string audio_url, std::vector<NotifySubtitle> subtitles);
    void StopNotification();
    void HandleNotificationFinished(uint32_t playback_id, bool success);

    // Activation task (runs in background)
    void ActivationTask();

    // Helper methods
    void CheckAssetsVersion();
    void CheckNewVersion();
    bool TakeAssetsOffer();  // Mini Taco: true when it restarts to fetch the pictures the server offered
    void InitializeProtocol();
    void ShowActivationCode(const std::string& code, const std::string& message);
    void SetListeningMode(ListeningMode mode);
    ListeningMode GetDefaultListeningMode() const;
    
    // State change handler called by state machine
    void OnStateChanged(DeviceState old_state, DeviceState new_state);
};


class TaskPriorityReset {
public:
    TaskPriorityReset(BaseType_t priority) {
        original_priority_ = uxTaskPriorityGet(NULL);
        vTaskPrioritySet(NULL, priority);
    }
    ~TaskPriorityReset() {
        vTaskPrioritySet(NULL, original_priority_);
    }

private:
    BaseType_t original_priority_;
};

#endif // _APPLICATION_H_

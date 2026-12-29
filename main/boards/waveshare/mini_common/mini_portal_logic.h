// Mini Taco: Wi-Fi networks that want something on a web page before they let anyone online: a hotel's "I agree"
// button, a cafe's room number. This file is the part with no hardware in it, so a computer can test it: telling an
// open network from one with such a page, reading the page, deciding what kind it is, and building the answer a
// browser would send.
//
// What the Mini does with a page:
//   - Only a button, a tick box, or one link ("agree" pages): it asks on the screen, and answers after a tap.
//   - Up to four boxes to type in ("sign-in" pages): it asks for each on the keyboard, then answers.
//   - Anything else (a page that only works with scripts, more boxes, a CAPTCHA, a payment, a social sign-in):
//     it does not try, and says so.
// No script from a page is ever run. Nothing of the Mini's own (its token, a saved Wi-Fi password) is ever put
// into a request to such a page: every request here is built only from the page and from what was typed for it.
// Status: tested on a computer against pretend pages. Never run on a real network.
#ifndef MINI_PORTAL_LOGIC_H
#define MINI_PORTAL_LOGIC_H

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <utility>
#include <vector>

namespace mini {

constexpr size_t kPortalMaxPage = 64 * 1024;  // a bigger page is not read
constexpr int kPortalMaxRedirects = 5;        // "go to this other address", in a row
constexpr int kPortalMaxFields = 4;           // boxes to type in
constexpr int kPortalMaxSteps = 3;            // pages answered in a row before giving up
constexpr size_t kPortalMaxCookies = 16;
constexpr size_t kPortalMaxRemembered = 10;   // as many as there are saved networks

// The addresses asked to find out whether the network is open. Both answer "204, nothing" on an open network.
constexpr const char* kPortalProbeUrl = "http://connectivitycheck.gstatic.com/generate_204";
constexpr const char* kPortalProbeUrl2 = "http://cp.cloudflare.com/generate_204";

inline std::string PortalLower(std::string s) {
    for (char& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s;
}
inline bool PortalHasAny(const std::string& lower, std::initializer_list<const char*> words) {
    for (const char* w : words) {
        if (lower.find(w) != std::string::npos) return true;
    }
    return false;
}

// ---------- Addresses ----------

struct PortalUrl {
    bool ok = false;
    std::string scheme, host, path = "/", query;  // query without its "?"
    int port = 0;                                 // 0: the scheme's usual one

    std::string Origin() const {
        std::string s = scheme + "://" + host;
        if (port != 0) s += ":" + std::to_string(port);
        return s;
    }
    std::string Text() const { return Origin() + path + (query.empty() ? "" : "?" + query); }
};

// Only http and https addresses are read. Anything after "#" is dropped.
inline PortalUrl ParsePortalUrl(const std::string& text) {
    PortalUrl url;
    size_t colon = text.find("://");
    if (colon == std::string::npos) return url;
    url.scheme = PortalLower(text.substr(0, colon));
    if (url.scheme != "http" && url.scheme != "https") return url;
    size_t start = colon + 3;
    size_t end = text.find_first_of("/?#", start);
    std::string authority = text.substr(start, end == std::string::npos ? std::string::npos : end - start);
    size_t at = authority.rfind('@');
    if (at != std::string::npos) authority = authority.substr(at + 1);  // a name and password in an address are dropped
    size_t port = authority.rfind(':');
    if (port != std::string::npos && authority.find(']') == std::string::npos) {
        int n = std::atoi(authority.c_str() + port + 1);
        authority = authority.substr(0, port);
        if (n > 0 && n < 65536 && n != (url.scheme == "http" ? 80 : 443)) url.port = n;
    }
    url.host = PortalLower(authority);
    if (url.host.empty()) return url;
    for (char c : url.host) {
        if (!(std::isalnum(static_cast<unsigned char>(c)) || c == '.' || c == '-' || c == '_')) return url;
    }
    if (end != std::string::npos) {
        std::string rest = text.substr(end);
        size_t hash = rest.find('#');
        if (hash != std::string::npos) rest = rest.substr(0, hash);
        size_t q = rest.find('?');
        if (q != std::string::npos) {
            url.query = rest.substr(q + 1);
            rest = rest.substr(0, q);
        }
        if (!rest.empty()) url.path = rest;
    }
    url.ok = true;
    return url;
}

// "/a/b/../c/./d" becomes "/a/c/d".
inline std::string PortalCleanPath(const std::string& path) {
    std::vector<std::string> parts;
    size_t i = 0;
    bool dir = false;
    while (i <= path.size()) {
        size_t slash = path.find('/', i);
        if (slash == std::string::npos) slash = path.size();
        std::string part = path.substr(i, slash - i);
        dir = false;
        if (part == "..") {
            if (!parts.empty()) parts.pop_back();
            dir = true;
        } else if (part == ".") {
            dir = true;
        } else if (!part.empty()) {
            parts.push_back(part);
        } else if (slash == path.size()) {
            dir = true;  // it ended with "/"
        }
        i = slash + 1;
    }
    std::string out;
    for (const auto& p : parts) out += "/" + p;
    if (dir || out.empty()) out += "/";
    return out;
}

// The address a link on a page points to, the way a browser works it out. "" when it is not an http or https
// address (a "javascript:" or "mailto:" link, or nonsense).
inline std::string ResolvePortalUrl(const std::string& base_text, std::string ref) {
    PortalUrl base = ParsePortalUrl(base_text);
    if (!base.ok) return "";
    while (!ref.empty() && std::isspace(static_cast<unsigned char>(ref.front()))) ref.erase(ref.begin());
    while (!ref.empty() && std::isspace(static_cast<unsigned char>(ref.back()))) ref.pop_back();
    size_t hash = ref.find('#');
    if (hash != std::string::npos) ref = ref.substr(0, hash);
    std::string spaced;
    for (char c : ref) {
        if (c == ' ') spaced += "%20";
        else if (static_cast<unsigned char>(c) >= 0x20) spaced += c;
    }
    ref = spaced;
    if (ref.empty()) return base.Text();
    // Does it name its own scheme?
    size_t i = 0;
    while (i < ref.size() && (std::isalnum(static_cast<unsigned char>(ref[i])) || ref[i] == '+' || ref[i] == '-' || ref[i] == '.')) i++;
    if (i > 0 && i < ref.size() && ref[i] == ':' && std::isalpha(static_cast<unsigned char>(ref[0]))) {
        PortalUrl full = ParsePortalUrl(ref);
        if (!full.ok) return "";
        full.path = PortalCleanPath(full.path);
        return full.Text();
    }
    PortalUrl out = base;
    if (ref.compare(0, 2, "//") == 0) {
        out = ParsePortalUrl(base.scheme + ":" + ref);
        if (!out.ok) return "";
    } else if (ref[0] == '?') {
        out.query = ref.substr(1);
        return out.Text();
    } else {
        size_t q = ref.find('?');
        out.query = q == std::string::npos ? "" : ref.substr(q + 1);
        std::string path = ref.substr(0, q);
        if (path[0] != '/') {
            size_t slash = base.path.rfind('/');
            path = base.path.substr(0, slash + 1) + path;
        }
        out.path = path;
    }
    out.path = PortalCleanPath(out.path);
    return out.Text();
}

inline std::string PortalHost(const std::string& url) { return ParsePortalUrl(url).host; }

// A value the way a browser writes it into a form's answer: a space is "+", and anything unusual is "%XX".
inline std::string PortalEncode(const std::string& text) {
    std::string out;
    for (unsigned char c : text) {
        if (std::isalnum(c) || c == '-' || c == '_' || c == '.' || c == '*') {
            out += static_cast<char>(c);
        } else if (c == ' ') {
            out += '+';
        } else {
            char hex[4];
            std::snprintf(hex, sizeof(hex), "%%%02X", c);
            out += hex;
        }
    }
    return out;
}
inline std::string PortalDecode(const std::string& text) {
    std::string out;
    for (size_t i = 0; i < text.size(); i++) {
        if (text[i] == '+') {
            out += ' ';
        } else if (text[i] == '%' && i + 2 < text.size() && std::isxdigit(static_cast<unsigned char>(text[i + 1])) &&
                   std::isxdigit(static_cast<unsigned char>(text[i + 2]))) {
            out += static_cast<char>(std::strtol(text.substr(i + 1, 2).c_str(), nullptr, 16));
            i += 2;
        } else {
            out += text[i];
        }
    }
    return out;
}

// ---------- Reading a page ----------

// Text from a page as a person would read it: "&amp;" is "&", and runs of spaces and line breaks are one space.
inline std::string PortalText(const std::string& raw) {
    std::string out;
    bool space = false;
    auto put = [&](char c) {
        if (std::isspace(static_cast<unsigned char>(c))) {
            space = !out.empty();
            return;
        }
        if (space) out += ' ';
        space = false;
        out += c;
    };
    for (size_t i = 0; i < raw.size(); i++) {
        if (raw[i] != '&') {
            put(raw[i]);
            continue;
        }
        size_t semi = raw.find(';', i);
        if (semi == std::string::npos || semi - i > 8) {
            put('&');
            continue;
        }
        std::string name = PortalLower(raw.substr(i + 1, semi - i - 1));
        long code = -1;
        if (name == "amp") code = '&';
        else if (name == "lt") code = '<';
        else if (name == "gt") code = '>';
        else if (name == "quot") code = '"';
        else if (name == "apos") code = '\'';
        else if (name == "nbsp") code = ' ';
        else if (name.size() > 2 && name[0] == '#' && name[1] == 'x') code = std::strtol(name.c_str() + 2, nullptr, 16);
        else if (name.size() > 1 && name[0] == '#') code = std::strtol(name.c_str() + 1, nullptr, 10);
        if (code < 0) {
            put('&');
            continue;
        }
        put(code >= 0x20 && code < 0x7f ? static_cast<char>(code) : ' ');
        i = semi;
    }
    return out;
}

struct PortalField {
    // type is one of: hidden, text, password, checkbox, radio, submit, image, select, file. Every kind of box to
    // type in other than a password ("email", "tel", a "textarea") is "text".
    std::string type, name, value, label, id, hint;
    bool checked = false, required = false;
};
struct PortalForm {
    std::string action, method = "get";
    bool multipart = false;
    std::vector<PortalField> fields;
};
struct PortalLink {
    std::string href, text;
};
struct PortalPage {
    std::vector<PortalForm> forms;
    std::vector<PortalLink> links;
    std::string refresh;  // where a "go there by yourself" line points, "" when there is none
    bool script = false, captcha = false, payment = false, social = false;
};

namespace portal_detail {

struct Tag {
    std::string name;
    bool closing = false;
    std::vector<std::pair<std::string, std::string>> attrs;
    bool Has(const char* key) const {
        for (const auto& a : attrs) {
            if (a.first == key) return true;
        }
        return false;
    }
    std::string Get(const char* key) const {
        for (const auto& a : attrs) {
            if (a.first == key) return a.second;
        }
        return "";
    }
};

// Reads the tag that starts at html[i] ('<'). Returns the index just after it, or npos when it is not a tag.
inline size_t ReadTag(const std::string& html, size_t i, Tag* tag) {
    size_t n = html.size(), p = i + 1;
    if (p < n && html[p] == '/') {
        tag->closing = true;
        p++;
    }
    size_t start = p;
    while (p < n && (std::isalnum(static_cast<unsigned char>(html[p])) || html[p] == '-' || html[p] == ':')) p++;
    if (p == start || !std::isalpha(static_cast<unsigned char>(html[start]))) return std::string::npos;
    tag->name = PortalLower(html.substr(start, p - start));
    while (p < n) {
        while (p < n && (std::isspace(static_cast<unsigned char>(html[p])) || html[p] == '/')) p++;
        if (p >= n) break;
        if (html[p] == '>') return p + 1;
        size_t key = p;
        while (p < n && !std::isspace(static_cast<unsigned char>(html[p])) && html[p] != '=' && html[p] != '>' && html[p] != '/') p++;
        std::string name = PortalLower(html.substr(key, p - key));
        if (p == key) {
            p++;  // a stray character: step over it
            continue;
        }
        while (p < n && std::isspace(static_cast<unsigned char>(html[p]))) p++;
        std::string value;
        if (p < n && html[p] == '=') {
            p++;
            while (p < n && std::isspace(static_cast<unsigned char>(html[p]))) p++;
            if (p < n && (html[p] == '"' || html[p] == '\'')) {
                char quote = html[p++];
                size_t close = html.find(quote, p);
                if (close == std::string::npos) close = n;
                value = html.substr(p, close - p);
                p = close < n ? close + 1 : n;
            } else {
                size_t v = p;
                while (p < n && !std::isspace(static_cast<unsigned char>(html[p])) && html[p] != '>') p++;
                value = html.substr(v, p - v);
            }
        }
        // Attribute values keep their spaces, but "&amp;" in one is "&".
        std::string plain;
        for (size_t k = 0; k < value.size(); k++) {
            if (value.compare(k, 5, "&amp;") == 0) {
                plain += '&';
                k += 4;
            } else if (value.compare(k, 6, "&quot;") == 0) {
                plain += '"';
                k += 5;
            } else if (value.compare(k, 5, "&#39;") == 0) {
                plain += '\'';
                k += 4;
            } else {
                plain += value[k];
            }
        }
        tag->attrs.emplace_back(name, plain);
    }
    return n;
}

}  // namespace portal_detail

// Reads a page. It forgives broken pages the way a browser does, and it never runs a script.
inline PortalPage ReadPortalPage(const std::string& html) {
    using portal_detail::Tag;
    PortalPage page;
    const std::string lower = PortalLower(html);
    page.captcha = PortalHasAny(lower, {"captcha", "cf-turnstile"});
    page.payment = PortalHasAny(lower, {"js.stripe.com", "paypal.com", "checkout.stripe.com"});

    int form = -1;                                   // the form being read, -1 outside any
    std::vector<std::pair<std::string, std::string>> labels;  // "for" id, text
    std::string text;                                // text since the last point of interest
    // What is being collected, and where the text goes when its closing tag comes.
    bool in_label = false, in_button = false, in_link = false, in_select = false;
    std::string label_for, label_text, button_text, link_text, link_href;
    int label_first_field = 0, button_field = -1, select_field = -1;
    bool select_chosen = false;

    auto flush = [&]() {
        if (text.empty()) return;
        if (in_label) label_text += text;
        if (in_button) button_text += text;
        if (in_link) link_text += text;
        text.clear();
    };
    auto fields = [&]() -> std::vector<PortalField>* { return form >= 0 ? &page.forms[form].fields : nullptr; };

    size_t i = 0, n = html.size();
    while (i < n) {
        size_t lt = html.find('<', i);
        if (lt == std::string::npos) {
            text += html.substr(i);
            break;
        }
        text += html.substr(i, lt - i);
        if (html.compare(lt, 4, "<!--") == 0) {
            size_t end = html.find("-->", lt + 4);
            i = end == std::string::npos ? n : end + 3;
            continue;
        }
        if (lt + 1 < n && (html[lt + 1] == '!' || html[lt + 1] == '?')) {
            size_t end = html.find('>', lt);
            i = end == std::string::npos ? n : end + 1;
            continue;
        }
        Tag tag;
        size_t after = portal_detail::ReadTag(html, lt, &tag);
        if (after == std::string::npos) {
            text += '<';
            i = lt + 1;
            continue;
        }
        i = after;
        flush();
        const std::string& name = tag.name;
        if (!tag.closing && (name == "script" || name == "style" || name == "textarea" || name == "title")) {
            // What is inside these is not markup. Find the closing tag and step over it all.
            std::string close = "</" + name;
            size_t end = lower.find(close, i);
            std::string inside = html.substr(i, end == std::string::npos ? std::string::npos : end - i);
            if (end == std::string::npos) {
                i = n;
            } else {
                size_t gt = html.find('>', end);
                i = gt == std::string::npos ? n : gt + 1;
            }
            if (name == "script") {
                page.script = true;
            } else if (name == "textarea" && fields() != nullptr && !tag.Has("disabled")) {
                PortalField f;
                f.type = "text";
                f.name = tag.Get("name");
                f.id = tag.Get("id");
                f.hint = tag.Get("placeholder");
                f.value = tag.Has("readonly") ? PortalText(inside) : "";
                f.required = tag.Has("required");
                if (tag.Has("readonly")) f.type = "hidden";
                fields()->push_back(f);
            }
            continue;
        }
        if (name == "meta" && !tag.closing) {
            if (PortalLower(tag.Get("http-equiv")) == "refresh") {
                std::string content = tag.Get("content");
                size_t at = PortalLower(content).find("url=");
                if (at != std::string::npos) {
                    std::string to = content.substr(at + 4);
                    while (!to.empty() && (to.front() == '\'' || to.front() == '"' || to.front() == ' ')) to.erase(to.begin());
                    while (!to.empty() && (to.back() == '\'' || to.back() == '"' || to.back() == ' ')) to.pop_back();
                    if (page.refresh.empty()) page.refresh = to;
                }
            }
        } else if (name == "form") {
            if (tag.closing) {
                form = -1;
            } else {
                PortalForm f;
                f.action = tag.Get("action");
                f.method = PortalLower(tag.Get("method")) == "post" ? "post" : "get";
                f.multipart = PortalLower(tag.Get("enctype")).find("multipart") != std::string::npos;
                page.forms.push_back(f);
                form = static_cast<int>(page.forms.size()) - 1;
            }
        } else if (name == "label") {
            if (!tag.closing) {
                in_label = true;
                label_for = tag.Get("for");
                label_text.clear();
                label_first_field = fields() != nullptr ? static_cast<int>(fields()->size()) : 0;
            } else if (in_label) {
                in_label = false;
                std::string words = PortalText(label_text);
                if (!label_for.empty()) {
                    labels.emplace_back(label_for, words);
                } else if (fields() != nullptr) {
                    // A label wrapped around its box.
                    for (size_t k = label_first_field; k < fields()->size(); k++) {
                        if ((*fields())[k].label.empty()) (*fields())[k].label = words;
                    }
                }
            }
        } else if (name == "a") {
            if (!tag.closing) {
                in_link = true;
                link_href = tag.Get("href");
                link_text.clear();
            } else if (in_link) {
                in_link = false;
                if (!link_href.empty()) page.links.push_back({link_href, PortalText(link_text)});
            }
        } else if (name == "img" && !tag.closing) {
            text += " " + tag.Get("alt") + " ";  // a picture's words stand in for it
            flush();
        } else if (name == "select") {
            if (!tag.closing && fields() != nullptr && !tag.Has("disabled")) {
                PortalField f;
                f.type = "select";
                f.name = tag.Get("name");
                f.id = tag.Get("id");
                fields()->push_back(f);
                in_select = true;
                select_field = static_cast<int>(fields()->size()) - 1;
                select_chosen = false;
            } else if (tag.closing) {
                in_select = false;
            }
        } else if (name == "option" && !tag.closing && in_select && fields() != nullptr &&
                   select_field < static_cast<int>(fields()->size())) {
            // A browser sends the chosen choice, or the first one when none is marked.
            PortalField& f = (*fields())[select_field];
            if ((tag.Has("selected") && !f.checked) || !select_chosen) {
                f.value = tag.Get("value");
                f.checked = tag.Has("selected");  // for a list, "checked" means a line was marked as chosen
                select_chosen = true;
            }
        } else if (name == "button") {
            if (!tag.closing) {
                std::string type = PortalLower(tag.Get("type"));
                button_field = -1;
                in_button = true;
                button_text.clear();
                if (fields() != nullptr && !tag.Has("disabled") && (type.empty() || type == "submit")) {
                    PortalField f;
                    f.type = "submit";
                    f.name = tag.Get("name");
                    f.value = tag.Get("value");
                    f.id = tag.Get("id");
                    fields()->push_back(f);
                    button_field = static_cast<int>(fields()->size()) - 1;
                }
            } else if (in_button) {
                in_button = false;
                if (button_field >= 0 && fields() != nullptr && button_field < static_cast<int>(fields()->size())) {
                    (*fields())[button_field].label = PortalText(button_text);
                }
                button_field = -1;
            }
        } else if (name == "input" && !tag.closing && fields() != nullptr && !tag.Has("disabled")) {
            PortalField f;
            std::string type = PortalLower(tag.Get("type"));
            f.name = tag.Get("name");
            f.value = tag.Get("value");
            f.id = tag.Get("id");
            f.hint = tag.Get("placeholder");
            if (f.hint.empty()) f.hint = tag.Get("aria-label");
            if (f.hint.empty()) f.hint = tag.Get("title");
            f.checked = tag.Has("checked");
            f.required = tag.Has("required");
            std::string style = PortalLower(tag.Get("style"));
            style.erase(std::remove_if(style.begin(), style.end(), [](unsigned char c) { return std::isspace(c); }), style.end());
            if (type == "hidden" || tag.Has("readonly") || tag.Has("hidden") || style.find("display:none") != std::string::npos) {
                // Nobody can type in these, so they go back as they came. A tick box or a button that is hidden
                // stays what it is.
                if (type != "checkbox" && type != "radio" && type != "submit" && type != "image" && type != "button" && type != "reset") {
                    type = "hidden";
                }
            }
            if (type == "button" || type == "reset") {
                continue;  // these do nothing without a script
            }
            if (type == "hidden" || type == "password" || type == "checkbox" || type == "radio" || type == "submit" ||
                type == "image" || type == "file") {
                f.type = type;
            } else {
                f.type = "text";
            }
            if (f.type == "submit" || f.type == "image") {
                f.label = !f.value.empty() ? f.value : tag.Get("alt");
            }
            std::string what = PortalLower(f.name + " " + f.id + " " + tag.Get("autocomplete"));
            if (PortalHasAny(what, {"cc-number", "cardnumber", "card_number", "card-number", "creditcard", "credit_card",
                                    "cvv", "cvc", "cc-exp", "cc-csc"})) {
                page.payment = true;
            }
            fields()->push_back(f);
        }
    }
    flush();

    for (auto& f : page.forms) {
        std::string action = PortalLower(f.action);
        if (PortalHasAny(action, {"accounts.google.com", "facebook.com", "appleid.apple.com", "login.microsoftonline.com", "oauth"})) {
            page.social = true;
        }
        for (auto& field : f.fields) {
            if (field.label.empty() && !field.id.empty()) {
                for (const auto& l : labels) {
                    if (l.first == field.id) field.label = l.second;
                }
            }
            if (field.label.empty()) field.label = PortalText(field.hint);
            if (field.label.empty() && field.type == "password") field.label = "Password";
            if (field.label.empty()) field.label = field.name;
        }
    }
    for (const auto& link : page.links) {
        if (PortalHasAny(PortalLower(link.href), {"accounts.google.com", "facebook.com/", "appleid.apple.com",
                                                  "login.microsoftonline.com", "oauth", "twitter.com", "linkedin.com"})) {
            page.social = true;
        }
    }
    return page;
}

// ---------- Deciding what a page is ----------

enum class PortalKind { kAgree, kSignIn, kFollow, kBlocked };
enum class PortalWhy { kNone, kCaptcha, kPayment, kSocial, kScript, kTooManyFields, kTooBig, kRedirects, kNoAnswer, kUnknown, kStillClosed };

inline const char* PortalWhyName(PortalWhy why) {
    switch (why) {
        case PortalWhy::kNone: return "none";
        case PortalWhy::kCaptcha: return "a CAPTCHA";
        case PortalWhy::kPayment: return "a payment";
        case PortalWhy::kSocial: return "a social sign-in";
        case PortalWhy::kScript: return "a page that needs scripts";
        case PortalWhy::kTooManyFields: return "too many boxes to fill in";
        case PortalWhy::kTooBig: return "a page that is too big";
        case PortalWhy::kRedirects: return "too many redirects";
        case PortalWhy::kNoAnswer: return "no answer from the page";
        case PortalWhy::kStillClosed: return "the network stayed closed after the answer";
        default: return "a page the Mini does not understand";
    }
}

struct PortalPlan {
    PortalKind kind = PortalKind::kBlocked;
    PortalWhy why = PortalWhy::kUnknown;
    int form = -1;         // the form to send, -1 when the answer is a link
    int button = -1;       // the button to press in it, -1 when it has none
    std::vector<int> ask;  // the fields to ask for, in order
    std::string url;       // the link to open (kAgree with no form), or where the page says to go (kFollow)
};

namespace portal_detail {

inline bool SaysNo(const std::string& lower) {
    return PortalHasAny(lower, {"decline", "cancel", "reject", "disagree", "do not accept", "don't accept", "no thanks", "logout",
                                "log out", "sign out", "back"});
}
inline bool SaysYes(const std::string& lower) {
    return PortalHasAny(lower, {"accept", "agree", "connect", "continue", "login", "log in", "sign in", "submit", "start", "online",
                                "proceed", "enter", "free", "ok", "go"});
}
inline bool AboutTerms(const std::string& lower) {
    return PortalHasAny(lower, {"term", "accept", "agree", "policy", "condition", "tos", "rules", "aup"});
}

struct FormRead {
    bool usable = false;
    PortalWhy why = PortalWhy::kUnknown;
    int button = -1;
    std::vector<int> ask;
};

inline FormRead ReadForm(const PortalForm& form) {
    FormRead read;
    if (form.multipart) return read;
    bool any_button = false, radio_loose = false;
    std::vector<std::pair<std::string, bool>> radios;  // group name, one is checked
    int first_ok = -1;
    for (size_t i = 0; i < form.fields.size(); i++) {
        const PortalField& f = form.fields[i];
        if (f.type == "file") return read;
        if (f.type == "text" || f.type == "password") {
            if (!f.name.empty()) read.ask.push_back(static_cast<int>(i));
        } else if (f.type == "radio") {
            bool found = false;
            for (auto& r : radios) {
                if (r.first == f.name) {
                    r.second = r.second || f.checked;
                    found = true;
                }
            }
            if (!found) radios.emplace_back(f.name, f.checked);
        } else if (f.type == "submit" || f.type == "image") {
            any_button = true;
            std::string words = PortalLower(f.label + " " + f.value + " " + f.name);
            if (SaysNo(words)) continue;
            if (first_ok < 0) first_ok = static_cast<int>(i);
            if (read.button < 0 && SaysYes(words)) read.button = static_cast<int>(i);
        }
    }
    for (const auto& r : radios) radio_loose = radio_loose || !r.second;
    if (radio_loose) return read;  // a choice nobody has made, and the Mini will not make it
    if (read.button < 0) read.button = first_ok;
    if (any_button && read.button < 0) return read;  // every button says no
    if (static_cast<int>(read.ask.size()) > kPortalMaxFields) {
        read.why = PortalWhy::kTooManyFields;
        return read;
    }
    read.usable = true;
    return read;
}

}  // namespace portal_detail

inline PortalPlan PlanPortal(const PortalPage& page) {
    PortalPlan plan;
    if (page.captcha) {
        plan.why = PortalWhy::kCaptcha;
        return plan;
    }
    if (page.payment) {
        plan.why = PortalWhy::kPayment;
        return plan;
    }
    // A form with nothing to type wins over one that needs typing: it is less to ask of a child.
    int agree = -1, sign_in = -1;
    PortalWhy form_why = PortalWhy::kUnknown;
    std::vector<portal_detail::FormRead> reads;
    for (size_t i = 0; i < page.forms.size(); i++) {
        reads.push_back(portal_detail::ReadForm(page.forms[i]));
        const auto& read = reads.back();
        if (!read.usable) {
            if (form_why == PortalWhy::kUnknown) form_why = read.why;
        } else if (read.ask.empty()) {
            if (agree < 0) agree = static_cast<int>(i);
        } else if (sign_in < 0) {
            sign_in = static_cast<int>(i);
        }
    }
    int pick = agree >= 0 ? agree : sign_in;
    if (pick >= 0) {
        plan.kind = agree >= 0 ? PortalKind::kAgree : PortalKind::kSignIn;
        plan.why = PortalWhy::kNone;
        plan.form = pick;
        plan.button = reads[pick].button;
        plan.ask = reads[pick].ask;
        return plan;
    }
    if (!page.forms.empty()) {
        plan.why = page.social && form_why == PortalWhy::kUnknown ? PortalWhy::kSocial : form_why;
        return plan;
    }
    if (!page.refresh.empty()) {
        plan.kind = PortalKind::kFollow;
        plan.why = PortalWhy::kNone;
        plan.url = page.refresh;
        return plan;
    }
    // One obvious link. Links to the rules, to help, and to nowhere do not count.
    std::vector<int> real, yes;
    for (size_t i = 0; i < page.links.size(); i++) {
        std::string href = PortalLower(page.links[i].href), words = PortalLower(page.links[i].text);
        while (!href.empty() && std::isspace(static_cast<unsigned char>(href.front()))) href.erase(href.begin());
        if (href.empty() || href[0] == '#' || href.compare(0, 11, "javascript:") == 0 || href.compare(0, 7, "mailto:") == 0 ||
            href.compare(0, 4, "tel:") == 0) {
            continue;
        }
        if (PortalHasAny(href + " " + words, {"terms", "privacy", "policy", "help", "about", "faq", "support", "contact",
                                                "conditions", "legal", "accounts.google.com", "facebook.com", "appleid.apple.com",
                                                "login.microsoftonline.com", "oauth", "twitter.com", "linkedin.com"})) {
            continue;
        }
        if (portal_detail::SaysNo(words)) continue;
        real.push_back(static_cast<int>(i));
        if (portal_detail::SaysYes(words)) yes.push_back(static_cast<int>(i));
    }
    int link = real.size() == 1 ? real[0] : yes.size() == 1 ? yes[0] : -1;
    if (link >= 0) {
        plan.kind = PortalKind::kAgree;
        plan.why = PortalWhy::kNone;
        plan.url = page.links[link].href;
        return plan;
    }
    plan.why = page.social ? PortalWhy::kSocial : page.script ? PortalWhy::kScript : PortalWhy::kUnknown;
    return plan;
}

// ---------- Building the answer ----------

struct PortalRequest {
    std::string url;
    bool post = false;
    std::string body;  // for a post: "a=1&b=2"
};

// Whether a tick box goes back ticked. One that came ticked stays so. An unticked one is ticked when the page
// insists on it, when it is the only one, or when it is about the rules: the tap on "Agree" is the agreement.
// Any other box (a newsletter, say) stays as it came.
inline bool PortalTicks(const PortalForm& form, size_t index) {
    const PortalField& f = form.fields[index];
    if (f.checked || f.required) return true;
    int boxes = 0;
    for (const auto& other : form.fields) boxes += other.type == "checkbox" ? 1 : 0;
    return boxes == 1 || portal_detail::AboutTerms(PortalLower(f.label + " " + f.name + " " + f.id));
}

// What a browser would send for this form. typed holds one text for each field in plan.ask, in that order.
inline PortalRequest BuildPortalAnswer(const std::string& page_url, const PortalForm& form, const PortalPlan& plan,
                                       const std::vector<std::string>& typed) {
    std::string body;
    auto add = [&](const std::string& name, const std::string& value) {
        if (!body.empty()) body += '&';
        body += PortalEncode(name) + "=" + PortalEncode(value);
    };
    for (size_t i = 0; i < form.fields.size(); i++) {
        const PortalField& f = form.fields[i];
        if (f.type == "submit" || f.type == "image") {
            if (static_cast<int>(i) != plan.button) continue;  // only the button that was pressed is sent
            if (f.type == "image") {
                add(f.name.empty() ? "x" : f.name + ".x", "1");
                add(f.name.empty() ? "y" : f.name + ".y", "1");
            } else if (!f.name.empty()) {
                add(f.name, f.value);
            }
            continue;
        }
        if (f.name.empty()) continue;
        if (f.type == "checkbox") {
            if (PortalTicks(form, i)) add(f.name, f.value.empty() ? "on" : f.value);
        } else if (f.type == "radio") {
            if (f.checked) add(f.name, f.value.empty() ? "on" : f.value);
        } else if (f.type == "text" || f.type == "password") {
            std::string value = f.value;
            for (size_t k = 0; k < plan.ask.size(); k++) {
                if (plan.ask[k] == static_cast<int>(i) && k < typed.size()) value = typed[k];
            }
            add(f.name, value);
        } else {
            add(f.name, f.value);  // hidden, and a list's chosen line
        }
    }
    PortalRequest request;
    std::string action = ResolvePortalUrl(page_url, form.action);
    if (action.empty()) return request;  // a form that posts to something that is not a web address
    if (form.method == "post") {
        request.url = action;
        request.post = true;
        request.body = body;
    } else {
        PortalUrl url = ParsePortalUrl(action);
        url.query = body;  // a browser replaces whatever followed "?" in the address
        request.url = url.Text();
    }
    return request;
}

// The request that answers a page: its form, or its one link. url is "" when there is nothing to send.
inline PortalRequest PortalAnswer(const std::string& page_url, const PortalPage& page, const PortalPlan& plan,
                                  const std::vector<std::string>& typed) {
    if (plan.kind != PortalKind::kAgree && plan.kind != PortalKind::kSignIn) return {};
    if (plan.form >= 0 && plan.form < static_cast<int>(page.forms.size())) {
        return BuildPortalAnswer(page_url, page.forms[plan.form], plan, typed);
    }
    PortalRequest request;
    request.url = ResolvePortalUrl(page_url, plan.url);
    return request;
}

// ---------- Talking to the network ----------

struct PortalResponse {
    bool ok = false;                   // an answer came at all
    int status = 0;
    std::string location;              // where a redirect points
    std::vector<std::string> cookies;  // each "Set-Cookie" line
    std::string body;
    bool too_big = false;              // the page was over kPortalMaxPage, and its body was dropped
};

enum class PortalProbe { kOpen, kPortal, kUnknown };

// What the answer to a "is the network open?" request means.
inline PortalProbe ReadPortalProbe(const PortalResponse& r) {
    if (!r.ok) return PortalProbe::kUnknown;
    if (r.status == 204) return PortalProbe::kOpen;
    if (r.status == 200) return r.body.empty() && !r.too_big ? PortalProbe::kOpen : PortalProbe::kPortal;
    if (r.status >= 300 && r.status < 400) return PortalProbe::kPortal;
    if (r.status == 511) return PortalProbe::kPortal;  // "network sign-in needed"
    return PortalProbe::kUnknown;
}

// The cookies of one visit. They live in memory only, and go back only to the site that set them.
class PortalCookies {
public:
    void Take(const std::string& host, const std::string& line) {
        size_t semi = line.find(';');
        std::string pair = line.substr(0, semi);
        size_t eq = pair.find('=');
        if (eq == std::string::npos || eq == 0) return;
        Cookie c;
        c.name = Trim(pair.substr(0, eq));
        c.value = Trim(pair.substr(eq + 1));
        c.domain = host;
        while (semi != std::string::npos) {
            size_t next = line.find(';', semi + 1);
            std::string attr = Trim(line.substr(semi + 1, next == std::string::npos ? std::string::npos : next - semi - 1));
            if (PortalLower(attr).compare(0, 7, "domain=") == 0) {
                std::string domain = PortalLower(attr.substr(7));
                if (!domain.empty() && domain[0] == '.') domain.erase(domain.begin());
                // A site may set a cookie for itself or for a domain it is part of, never for someone else.
                if (!domain.empty() && domain.find('.') != std::string::npos && Within(host, domain)) {
                    c.domain = domain;
                    c.host_only = false;
                }
            }
            semi = next;
        }
        if (c.name.empty() || c.value.size() > 1024) return;
        for (size_t i = 0; i < cookies_.size(); i++) {
            if (cookies_[i].name == c.name && cookies_[i].domain == c.domain) {
                cookies_.erase(cookies_.begin() + static_cast<long>(i));
                break;
            }
        }
        if (c.value.empty()) return;  // an empty value takes the cookie away
        if (cookies_.size() >= kPortalMaxCookies) cookies_.erase(cookies_.begin());
        cookies_.push_back(c);
    }
    std::string For(const std::string& host) const {
        std::string out;
        for (const auto& c : cookies_) {
            if (c.host_only ? host != c.domain : !Within(host, c.domain)) continue;
            if (!out.empty()) out += "; ";
            out += c.name + "=" + c.value;
        }
        return out;
    }
    size_t size() const { return cookies_.size(); }

private:
    struct Cookie {
        std::string name, value, domain;
        bool host_only = true;  // set with no domain: it goes back to that exact site only
    };
    static std::string Trim(std::string s) {
        while (!s.empty() && std::isspace(static_cast<unsigned char>(s.front()))) s.erase(s.begin());
        while (!s.empty() && std::isspace(static_cast<unsigned char>(s.back()))) s.pop_back();
        return s;
    }
    static bool Within(const std::string& host, const std::string& domain) {
        if (host == domain) return true;
        return host.size() > domain.size() && host.compare(host.size() - domain.size(), domain.size(), domain) == 0 &&
               host[host.size() - domain.size() - 1] == '.';
    }
    std::vector<Cookie> cookies_;
};

struct PortalLoaded {
    bool ok = false;
    PortalWhy why = PortalWhy::kNone;  // when not ok
    std::string url;                   // the address of the page that was read
    PortalPage page;
    PortalPlan plan;
    int requests = 0;                  // how many requests it took
};

// Sends a request and follows where it leads, the way a browser does without scripts: redirects, and pages that
// say "go there by yourself". It stops at the first page with something on it, after kPortalMaxRedirects hops, or
// when a page is too big. fetch(request, cookies) -> PortalResponse does the one request; it is given the cookie
// line for the request's site and nothing else.
template <class Fetch>
PortalLoaded LoadPortal(Fetch&& fetch, PortalCookies& jar, PortalRequest request) {
    PortalLoaded out;
    for (int hop = 0; hop <= kPortalMaxRedirects; hop++) {
        const std::string host = PortalHost(request.url);
        if (host.empty()) {
            out.why = PortalWhy::kUnknown;
            return out;
        }
        PortalResponse r = fetch(request, jar.For(host));
        out.requests++;
        if (!r.ok) {
            r = fetch(request, jar.For(host));  // one more try, and no more
            out.requests++;
        }
        if (!r.ok) {
            out.why = PortalWhy::kNoAnswer;
            return out;
        }
        for (const auto& line : r.cookies) jar.Take(host, line);
        out.url = request.url;
        if (r.status >= 300 && r.status < 400) {
            std::string next = ResolvePortalUrl(request.url, r.location);
            if (r.location.empty() || next.empty()) {
                out.why = PortalWhy::kUnknown;
                return out;
            }
            // 307 and 308 repeat the request as it was. The others turn into a plain "get".
            if (r.status != 307 && r.status != 308) {
                request.post = false;
                request.body.clear();
            }
            request.url = next;
            continue;
        }
        if (r.too_big || r.body.size() > kPortalMaxPage) {
            out.why = PortalWhy::kTooBig;
            return out;
        }
        if (r.status == 204 || r.body.empty()) {
            // Nothing to read. After an answer this is common: the caller asks again whether the network is open.
            out.ok = true;
            out.plan.kind = PortalKind::kBlocked;
            out.plan.why = PortalWhy::kUnknown;
            return out;
        }
        out.page = ReadPortalPage(r.body);
        out.plan = PlanPortal(out.page);
        if (out.plan.kind == PortalKind::kFollow) {
            std::string next = ResolvePortalUrl(request.url, out.plan.url);
            if (next.empty()) {
                out.why = PortalWhy::kUnknown;
                return out;
            }
            request = PortalRequest{next, false, ""};
            continue;
        }
        out.ok = true;
        return out;
    }
    out.why = PortalWhy::kRedirects;
    return out;
}

// ---------- Remembering a tap ----------
// A network whose page was agreed to by a tap is agreed to again by itself when the page comes back, as long as
// the page comes from the same site. Only "agree" pages: something typed is never kept. The list is text, one
// line for each network: the network's name and the site, both written so that no odd character can break a line.

inline std::string PortalRememberLine(const std::string& ssid, const std::string& host) {
    return PortalEncode(ssid) + "\t" + PortalEncode(host);
}
inline std::vector<std::string> PortalLines(const std::string& list) {
    std::vector<std::string> lines;
    size_t i = 0;
    while (i < list.size()) {
        size_t nl = list.find('\n', i);
        if (nl == std::string::npos) nl = list.size();
        if (nl > i) lines.push_back(list.substr(i, nl - i));
        i = nl + 1;
    }
    return lines;
}
inline std::string PortalJoin(const std::vector<std::string>& lines) {
    std::string out;
    for (const auto& l : lines) out += l + "\n";
    return out;
}
inline bool PortalRemembered(const std::string& list, const std::string& ssid, const std::string& host) {
    if (ssid.empty() || host.empty()) return false;
    const std::string want = PortalRememberLine(ssid, host);
    for (const auto& line : PortalLines(list)) {
        if (line == want) return true;
    }
    return false;
}
inline std::string PortalForget(const std::string& list, const std::string& ssid) {
    std::vector<std::string> keep;
    const std::string start = PortalEncode(ssid) + "\t";
    for (const auto& line : PortalLines(list)) {
        if (line.compare(0, start.size(), start) != 0) keep.push_back(line);
    }
    return PortalJoin(keep);
}
// One site for each network: a new tap replaces the old line.
inline std::string PortalRemember(const std::string& list, const std::string& ssid, const std::string& host) {
    if (ssid.empty() || host.empty()) return list;
    std::vector<std::string> lines = PortalLines(PortalForget(list, ssid));
    lines.push_back(PortalRememberLine(ssid, host));
    while (lines.size() > kPortalMaxRemembered) lines.erase(lines.begin());
    return PortalJoin(lines);
}
// Drops every network that is no longer saved, so forgetting a network anywhere forgets its tap too.
inline std::string PortalKeepSaved(const std::string& list, const std::vector<std::string>& saved) {
    std::vector<std::string> keep;
    for (const auto& line : PortalLines(list)) {
        std::string ssid = PortalDecode(line.substr(0, line.find('\t')));
        for (const auto& s : saved) {
            if (s == ssid) {
                keep.push_back(line);
                break;
            }
        }
    }
    return PortalJoin(keep);
}
// May the Mini answer this page with no tap?
inline bool PortalMayAnswerAlone(const PortalPlan& plan, const std::string& list, const std::string& ssid, const std::string& host) {
    return plan.kind == PortalKind::kAgree && PortalRemembered(list, ssid, host);
}

// ---------- What the Mini says ----------

// For the status report: "none", "accepted", "signed_in", or "blocked".
enum class PortalState { kNone, kAccepted, kSignedIn, kBlocked };
inline const char* PortalStateName(PortalState s) {
    switch (s) {
        case PortalState::kAccepted: return "accepted";
        case PortalState::kSignedIn: return "signed_in";
        case PortalState::kBlocked: return "blocked";
        default: return "none";
    }
}

// A network's name short enough for the screen, with nothing in it but plain characters.
inline std::string PortalShortName(const std::string& ssid, size_t max = 20) {
    std::string out;
    for (unsigned char c : ssid) out += c >= 0x20 && c < 0x7f ? static_cast<char>(c) : '?';
    if (out.size() > max) out = out.substr(0, max - 3) + "...";
    return out;
}
inline std::string PortalAgreeText(const std::string& ssid) {
    return "\"" + PortalShortName(ssid) + "\" asks you to agree to its rules first.";
}
constexpr const char* kPortalBlockedText = "This Wi-Fi needs a sign-in that Taco cannot do";
constexpr const char* kPortalAgreeYes = "Agree and connect";
constexpr const char* kPortalAgreeNo = "Not now";
constexpr const char* kPortalRetry = "Try again";
constexpr const char* kPortalOther = "Other Wi-Fi";

}  // namespace mini

#endif

// radio_finder.cpp  --  "Find stations near me" for local radio. See radio_finder.hpp.
#include "radio_finder.hpp"
#include "json_lite.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <set>

#ifdef _WIN32
#include <windows.h>
#include <winhttp.h>
#endif

namespace fm {
namespace {

std::string lower(std::string s)
{
    for (char& c : s) c = (char)std::tolower((unsigned char)c);
    return s;
}

std::string trim(const std::string& s)
{
    const size_t a = s.find_first_not_of(" \t\r\n");
    if (a == std::string::npos) return {};
    const size_t b = s.find_last_not_of(" \t\r\n");
    return s.substr(a, b - a + 1);
}

// Cut to at most n bytes without splitting a UTF-8 character.
std::string cut_utf8(std::string s, size_t n)
{
    if (s.size() <= n) return s;
    while (n > 0 && ((unsigned char)s[n] & 0xC0) == 0x80) --n;
    return trim(s.substr(0, n));
}

[[maybe_unused]] std::string url_encode(const std::string& s)
{
    static const char* hex = "0123456789ABCDEF";
    std::string out;
    for (unsigned char c : s) {
        if (std::isalnum(c) || c == '-' || c == '_' || c == '.' || c == '~') out += (char)c;
        else { out += '%'; out += hex[c >> 4]; out += hex[c & 15]; }
    }
    return out;
}

// Splits "Name=URL | genre" (the format load_stations reads). False when the line isn't a station.
bool split_station(const std::string& line, StationLine& st)
{
    const size_t h = line.find("=http");
    if (h == std::string::npos) return false;
    st.name = trim(line.substr(0, h));
    std::string url = trim(line.substr(h + 1));
    st.genre.clear();
    if (const size_t bar = url.rfind('|'); bar != std::string::npos) {
        st.genre = lower(trim(url.substr(bar + 1)));
        url = trim(url.substr(0, bar));
    }
    st.url = url;
    return !st.name.empty() && !st.url.empty();
}

template <class F> void each_line(const std::string& text, F f)
{
    size_t a = 0;
    while (a <= text.size()) {
        size_t b = text.find('\n', a);
        if (b == std::string::npos) b = text.size();
        std::string line = text.substr(a, b - a);
        if (!line.empty() && line.back() == '\r') line.pop_back();
        f(line, a, b);
        if (b == text.size()) break;
        a = b + 1;
    }
}

bool off_line(const std::string& t) { return lower(t.substr(0, 5)) == "#off " || lower(t) == "#off"; }

} // namespace

std::string radio_genre_for(const std::string& tags, const std::string& name)
{
    // Tags are a comma separated list. A rule matches when one tag contains its word.
    std::vector<std::string> list;
    {
        std::string t = lower(tags);
        size_t a = 0;
        while (a <= t.size()) {
            size_t b = t.find(',', a);
            if (b == std::string::npos) b = t.size();
            if (auto one = trim(t.substr(a, b - a)); !one.empty()) list.push_back(one);
            a = b + 1;
        }
    }
    const std::string n = lower(name);
    auto has = [&](const char* word) {
        for (auto& t : list) if (t.find(word) != std::string::npos) return true;
        return false;
    };
    // Most specific first: "classic rock" before "rock", "smooth jazz" before "jazz".
    static const struct { const char* word; const char* genre; } rules[] = {
        {"smooth jazz", "smooth_jazz"}, {"classic rock", "classic_rock"}, {"classic country", "country_classic"},
        {"country", "country_modern"}, {"alternative", "modern_rock"}, {"alt rock", "modern_rock"},
        {"modern rock", "modern_rock"}, {"indie rock", "modern_rock"}, {"metal", "metal"}, {"punk", "punk"},
        {"classic hits", "eighties"}, {"80s", "eighties"}, {"oldies", "eighties"}, {"hip hop", "hip_hop"},
        {"hip-hop", "hip_hop"}, {"hiphop", "hip_hop"}, {"rap", "hip_hop"}, {"r&b", "pop_rnb"}, {"rnb", "pop_rnb"},
        {"reggae", "reggae"}, {"latin", "latin"}, {"mexican", "latin"}, {"salsa", "latin"}, {"soul", "soul"},
        {"funk", "funk"}, {"blues", "blues"}, {"classical", "classical"}, {"jazz", "jazz"}, {"house", "club_house"},
        {"techno", "club_techno"}, {"edm", "dance"}, {"dance", "dance"}, {"electronic", "dance"},
        {"trance", "dance"}, {"rock", "rock"}, {"news", "talk_radio"}, {"talk", "talk_radio"},
        {"sports", "talk_radio"}, {"public radio", "talk_radio"}, {"current affairs", "talk_radio"},
        {"top 40", "pop"}, {"top40", "pop"}, {"adult contemporary", "pop"}, {"hot ac", "pop"}, {"chr", "pop"},
        {"hits", "pop"}, {"pop", "pop"}, {"chillout", "meditation"}, {"ambient", "meditation"},
        {"lounge", "meditation"},
    };
    for (auto& r : rules) if (has(r.word)) return r.genre;
    // No useful tags: a few names say it plainly.
    static const struct { const char* word; const char* genre; } names[] = {
        {"country", "country_modern"}, {"jazz", "jazz"}, {"rock", "rock"}, {"news", "talk_radio"},
        {"talk", "talk_radio"}, {"sports", "talk_radio"}, {"classical", "classical"}, {"hits", "pop"},
    };
    for (auto& r : names) if (n.find(r.word) != std::string::npos) return r.genre;
    return {};
}

std::string radio_clean_name(const std::string& raw)
{
    std::string s = trim(raw);
    // A nickname in quotes is what people call the station: CIWV-FM "Wave 98.3" -> Wave 98.3.
    for (auto [open, close] : {std::pair<std::string, std::string>{"\"", "\""},
                               {"\xE2\x80\x9C", "\xE2\x80\x9D"}}) {   // " and curly quotes
        const size_t a = s.find(open);
        if (a == std::string::npos) continue;
        const size_t b = s.find(close, a + open.size());
        if (b == std::string::npos) continue;
        std::string inner = trim(s.substr(a + open.size(), b - a - open.size()));
        if (inner.size() >= 2) { s = inner; break; }
    }
    // Drop what comes after " (" or " - ": mostly the city and the stream format.
    for (const char* cut : {" (", " - ", " | ", ", "}) {
        const size_t c = s.find(cut);
        if (c != std::string::npos && c >= 3) s = s.substr(0, c);
    }
    std::string out;
    for (char c : s) if (c != '=' && c != '|' && c != '#' && (unsigned char)c >= 32) out += c;
    out = cut_utf8(trim(out), 40);
    return out.empty() ? cut_utf8(trim(raw), 40) : out;
}

std::vector<StationLine> radio_file_parse(const std::string& text)
{
    std::vector<StationLine> out;
    each_line(text, [&](const std::string& raw, size_t, size_t) {
        std::string t = trim(raw);
        if (t.size() >= 3 && (unsigned char)t[0] == 0xEF && (unsigned char)t[1] == 0xBB && (unsigned char)t[2] == 0xBF)
            t = trim(t.substr(3));
        StationLine st;
        if (off_line(t)) {
            st.on = false;
            t = trim(t.substr(std::min<size_t>(4, t.size())));
        } else if (t.empty() || t[0] == '#' || t[0] == ';') return;
        if (split_station(t, st)) out.push_back(std::move(st));
    });
    return out;
}

std::string radio_file_set(const std::string& text, const std::string& url, bool on)
{
    std::string out;
    out.reserve(text.size() + 8);
    bool done = false;
    each_line(text, [&](const std::string& raw, size_t a, size_t b) {
        std::string line = raw;
        std::string t = trim(raw);
        const bool off = off_line(t);
        StationLine st;
        if (!done && (off || (!t.empty() && t[0] != '#' && t[0] != ';')) &&
            split_station(off ? trim(t.substr(4)) : t, st) && st.url == url) {
            done = true;
            const std::string body = off ? trim(t.substr(4)) : t;
            line = on ? body : "#off " + body;
        }
        out += line;
        if (b > a && text[b - 1] == '\r') out += '\r';
        if (b < text.size()) out += '\n';
    });
    return out;
}

std::string radio_file_merge(const std::string& text, const std::vector<FoundStation>& found,
                             const std::string& place, int on_count, int& added)
{
    added = 0;
    std::set<std::string> urls, names;
    for (auto& st : radio_file_parse(text)) { urls.insert(st.url); names.insert(lower(st.name)); }
    std::string block;
    int on = 0;
    for (auto& f : found) {
        if (f.name.empty() || f.url.empty() || urls.count(f.url) || names.count(lower(f.name))) continue;
        urls.insert(f.url);
        names.insert(lower(f.name));
        const bool start_on = !f.genre.empty() && on < on_count;
        if (start_on) ++on;
        block += (start_on ? "" : "#off ") + f.name + "=" + f.url + " | " + (f.genre.empty() ? "none" : f.genre) + "\n";
        ++added;
    }
    if (!added) return text;
    std::string out = text;
    if (!out.empty() && out.back() != '\n') out += "\n";
    out += "\n# Found near " + place + ". Lines starting with #off are turned off.\n" + block;
    return out;
}

#ifdef _WIN32
namespace {

std::wstring widen(const std::string& s)
{
    if (s.empty()) return {};
    const int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), (int)s.size(), nullptr, 0);
    std::wstring w(n, L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.data(), (int)s.size(), w.data(), n);
    return w;
}

// GET over HTTPS. Returns the HTTP status (0 = no answer) and the body.
unsigned long https_get(const std::wstring& host, const std::string& path, std::string& body)
{
    body.clear();
    HINTERNET ses = WinHttpOpen(L"GTA6-Custom-Radio/1.7", WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY, WINHTTP_NO_PROXY_NAME,
                                WINHTTP_NO_PROXY_BYPASS, 0);
    if (!ses) ses = WinHttpOpen(L"GTA6-Custom-Radio/1.7", WINHTTP_ACCESS_TYPE_DEFAULT_PROXY, WINHTTP_NO_PROXY_NAME,
                                WINHTTP_NO_PROXY_BYPASS, 0);
    if (!ses) return 0;
    WinHttpSetTimeouts(ses, 8000, 8000, 10000, 20000);
    HINTERNET con = WinHttpConnect(ses, host.c_str(), INTERNET_DEFAULT_HTTPS_PORT, 0);
    HINTERNET req = con ? WinHttpOpenRequest(con, L"GET", widen(path).c_str(), nullptr, WINHTTP_NO_REFERER,
                                             WINHTTP_DEFAULT_ACCEPT_TYPES, WINHTTP_FLAG_SECURE)
                        : nullptr;
    unsigned long status = 0;
    if (req && WinHttpSendRequest(req, L"Accept: application/json\r\n", (DWORD)-1L, WINHTTP_NO_REQUEST_DATA, 0, 0, 0) &&
        WinHttpReceiveResponse(req, nullptr)) {
        DWORD sz = sizeof status;
        WinHttpQueryHeaders(req, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, WINHTTP_HEADER_NAME_BY_INDEX,
                            &status, &sz, WINHTTP_NO_HEADER_INDEX);
        char buf[16384];
        for (;;) {
            DWORD got = 0;
            if (!WinHttpReadData(req, buf, sizeof buf, &got) || !got) break;
            body.append(buf, got);
            if (body.size() > (8u << 20)) break;   // far more than any answer here
        }
    }
    if (req) WinHttpCloseHandle(req);
    if (con) WinHttpCloseHandle(con);
    WinHttpCloseHandle(ses);
    return status;
}

bool get_json(const std::wstring& host, const std::string& path, json::Json& out)
{
    std::string body;
    if (https_get(host, path, body) != 200 || body.empty()) return false;
    json::JsonParser p{body.data(), body.data() + body.size()};
    out = {};
    return p.value(out);
}

// Radio Browser runs on a few servers; use the first that answers.
bool radio_browser(const std::string& path, json::Json& out)
{
    for (const wchar_t* host : {L"de1.api.radio-browser.info", L"nl1.api.radio-browser.info",
                                L"at1.api.radio-browser.info", L"de2.api.radio-browser.info"})
        if (get_json(host, path, out) && out.kind == json::Json::Arr) return true;
    return false;
}

} // namespace

std::string radio_find_near(const std::string& typed, std::vector<FoundStation>& out, std::string& place)
{
    out.clear();
    place.clear();
    // "Springfield, US" or "Springfield, Illinois": the part after the comma picks among same-named places.
    std::string city = trim(typed), hint;
    if (const size_t c = city.find(','); c != std::string::npos) {
        hint = lower(trim(city.substr(c + 1)));
        city = trim(city.substr(0, c));
    }
    if (city.empty()) return "Type your city first (Your city, just below Local Radio).";

    json::Json geo;
    if (!get_json(L"geocoding-api.open-meteo.com",
                  "/v1/search?name=" + url_encode(city) + "&count=10&language=en&format=json", geo))
        return "Could not look up your city. Check your internet connection and try again.";
    const json::Json* results = geo.get("results");
    const json::Json* pick = nullptr;
    if (results && results->kind == json::Json::Arr) {
        for (auto& r : results->arr) {
            if (hint.empty()) { pick = &r; break; }
            const std::string cc = lower(r.s("country_code")), country = lower(r.s("country")),
                              state = lower(r.s("admin1"));
            if (hint == cc || (!country.empty() && country.find(hint) == 0) || (!state.empty() && state.find(hint) == 0) ||
                (hint == "usa" && cc == "us") || (hint == "uk" && cc == "gb")) { pick = &r; break; }
        }
        if (!pick && !results->arr.empty()) pick = &results->arr[0];
    }
    if (!pick) return "Could not find \"" + trim(typed) + "\". Check the spelling, or add the country (e.g. Springfield, US).";

    const double lat = pick->n("latitude"), lon = pick->n("longitude");
    const std::string cc = pick->s("country_code"), state = pick->s("admin1"), name = pick->s("name");
    place = name;
    if (!state.empty() && state != name) place += ", " + state;
    if (!pick->s("country").empty()) place += ", " + pick->s("country");

    char coords[96];
    snprintf(coords, sizeof coords, "geo_lat=%.4f&geo_long=%.4f&geo_distance=60000", lat, lon);
    const std::string common = "&hidebroken=true&order=clickcount&reverse=true&limit=150";

    // Stations that say where they are, near the city first; then stations of the same state or
    // province (many don't give a location), those naming the city first.
    std::vector<const json::Json*> near_list, named, rest;
    json::Json by_geo, by_state;
    const bool got_geo = radio_browser(std::string("/json/stations/search?") + coords + common, by_geo);
    const bool got_state = !state.empty() && radio_browser("/json/stations/search?countrycode=" + url_encode(cc) +
                                                           "&state=" + url_encode(state) + "&stateExact=true" + common, by_state);
    if (!got_geo && !got_state) return "Could not reach the radio station list. Check your internet connection and try again.";
    for (auto& s : by_geo.arr) near_list.push_back(&s);
    const std::string city_l = lower(name);
    for (auto& s : by_state.arr) {
        const std::string n = lower(s.s("name"));
        (n.find(city_l) != std::string::npos ? named : rest).push_back(&s);
    }
    std::set<std::string> seen_url, seen_name;
    for (auto* list : {&near_list, &named, &rest}) {
        for (const json::Json* s : *list) {
            std::string url = s->s("url_resolved");
            if (url.empty()) url = s->s("url");
            url = trim(url);
            if (url.rfind("http", 0) != 0 || url.find_first_of(" \t|") != std::string::npos) continue;
            FoundStation f;
            f.name = radio_clean_name(s->s("name"));
            if (f.name.empty() || f.name.find("=http") != std::string::npos) continue;
            if (!seen_url.insert(url).second || !seen_name.insert(lower(f.name)).second) continue;
            f.url = url;
            f.genre = radio_genre_for(s->s("tags"), s->s("name"));
            f.clicks = (int)s->n("clickcount");
            out.push_back(std::move(f));
            if (out.size() >= 40) break;
        }
        if (out.size() >= 40) break;
    }
    if (out.empty()) return "No radio stations found near " + place + ". Try a bigger city nearby.";
    return {};
}
#endif

} // namespace fm

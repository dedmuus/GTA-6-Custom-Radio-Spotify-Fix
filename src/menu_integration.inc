// Game tick integration. All UI, persistence and source mutations are serialized on the tick.
std::string key_label(int vk) {
    if (!vk)
        return "Off";
    if (auto name=fm::menu::key_name(vk); !name.empty()) return name;
    char s[10];
    std::snprintf(s, sizeof s, "0x%02X", vk);
    return s;
}
// The live levels change immediately. g_cfg retains the last saved values for
// the same optimistic file check used by Settings. Only the tick owns this queue.
static constexpr const char* outside_edit="Changed outside the menu. Close and reopen.";
struct VolumeSaves {
    struct Pending {
        uint64_t due=0;
        unsigned failures=0;
    } custom, builtin;
    int adjust(bool is_custom, int delta, uint64_t now){
        const int before=is_custom?g_engine.volume():g_game_vol;
        if(is_custom)g_engine.change_volume(delta);
        else g_game_vol=std::clamp(g_game_vol+delta,0,100);
        const int level=is_custom?g_engine.volume():g_game_vol;
        if(level!=before){
            auto& pending=is_custom?custom:builtin;
            pending={};
            if(level!=(is_custom?g_cfg.volume:g_cfg.game_radio_volume))pending.due=now+550;
            logf("custom-radio: %s volume %d",is_custom?"Custom":"built-in",level);
        }
        return level;
    }
    void flush(uint64_t now,bool force=false);
};
static VolumeSaves volume_saves;

// The file, live config and menu all use the same committed snapshot.
static void apply_live_option(const fm::menu::Field& f) {
    if (g_game_sound && (f.key=="world_genre" || f.key=="world_share")) {
        const char *genre=g_cfg.world_genre.c_str();
        if (f.key=="world_genre") {
            fm::wheel_set_world_genre(genre);
            fm::wheel_keep_genre(&logf);
        }
        fm::world_mix_set_policy(&logf,genre,g_cfg.world_share,g_cfg.wheel_mode);
        g_world_genre_applied=genre;   // a local radio station's own genre takes over again next tick
    }
    if ((f.key=="station_name" || f.key=="song_lines") && g_cfg.wheel_mode && g_cfg.custom_text && fm::text_hook_ready()) {
        const auto np=g_engine.now_playing();
        if (f.key=="station_name") fm::text_hook_set(g_cfg.show_song ? wheel_label(np) : g_cfg.station_name);
        else fm::text_hook_set_song(g_cfg.song_lines ? cut_text(np.title) : "",g_cfg.song_lines ? cut_text(np.artist) : "");
    }
    if (f.key=="level_songs" || f.key=="level_mode" || f.key=="level_target")
        fm::level_configure({g_cfg.level_songs,g_cfg.level_target,g_cfg.level_album});
    if (f.key=="youtube_cache_mb") fm::yt_set_cache_limit(g_cfg.yt_cache_mb);
    apply_spotify_option(f.key);
    if (f.key == "wheel_text" || f.key == "song_max_chars")
        g_song_seq = ~0u;
    if (f.key == "volume") {
        volume_saves.custom={};
        g_engine.change_volume(g_cfg.volume - g_engine.volume());
    }
    if (f.key == "now_playing" && g_cfg.now_playing == 0) {
        g_np_card_ms = g_np_skip_ms = g_np_radio_ms = g_np_src_ms = 0;
    }
    if (f.key == "shuffle")
        g_engine.set_shuffle(g_cfg.shuffle);
    if (f.key == "radio_clock")
        g_engine.set_radio_clock(g_cfg.radio_clock);
    if (f.key == "game_radio_volume") {
        volume_saves.builtin={};
        g_game_vol = g_cfg.game_radio_volume;
    }
    if (f.key == "music_boost")
        fm::game_feed_set_boost_db(g_cfg.music_boost);
    if (f.key == "spotify_boost")
        fm::spotcap_set_boost_db(g_cfg.spotify_boost);
}
static std::string save_options(const std::vector<fm::menu::SettingEdit>& edits) {
    if (edits.empty()) return {};
    const auto path = g_dir + L"\\radio.ini";
    std::string text, err;
    if (!fm::menu::read_file(path,text)) return "Could not load your radio settings.";
    const auto current = fm::menu::values(text);
    auto next=text;
    for(const auto& edit:edits){
        const auto& f=*edit.field;
        if(f.tier==fm::menu::Tier::ini) return "This setting is managed in radio.ini.";
        if(!fm::menu::valid(f,edit.after)) return "Invalid setting.";
        const auto it=current.find(f.key);
        const auto& actual=it==current.end()?f.def:it->second;
        if(actual!=edit.before){
            // The volume queue holds integers, while an INI may spell 90 as 090.
            // Still reject malformed tokens and genuine concurrent changes.
            if((f.key!="volume" && f.key!="game_radio_volume") ||
               !fm::menu::valid(f,actual) || !fm::menu::valid(f,edit.before) ||
               std::atoi(actual.c_str())!=std::atoi(edit.before.c_str()))return outside_edit;
        }
        if(auto failure=preflight_spotify_option(f.key,edit.after); !failure.empty()) return failure;
        next=fm::menu::edited(next,f.key,edit.after);
    }
    const Config c=parse_config(next);
    if(!fm::menu::replace_file(path,text,next,err))return err;
    // Do not activate unrelated startup-only or externally edited fields.
    for(const auto& edit:edits){
        if(edit.field->restart)continue;
        const auto& f=*edit.field;
#define LIVE(name, member) if(f.key==name) g_cfg.member=c.member;
#include "menu_live.inc"
#undef LIVE
    }
    for(const auto& edit:edits) if(!edit.field->restart)apply_live_option(*edit.field);
    return {};
}
std::string save_option(const fm::menu::Field &f, const std::string &expected, const std::string &value) {
    return save_options({{&f,expected,value}});
}
std::string clipboard_text() {
    if (!OpenClipboard(nullptr)) return {};
    std::string out;
    if (HANDLE h = GetClipboardData(CF_UNICODETEXT)) {
        if (const wchar_t *data = static_cast<const wchar_t *>(GlobalLock(h))) {
            const auto len = (std::min)(GlobalSize(h) / sizeof(*data), size_t{32768});
            const wchar_t *end = std::find(data, data + len, L'\0');
            if (end != data + len) out = narrow(std::wstring(data, end));
            GlobalUnlock(h);
        }
    }
    CloseClipboard();
    return out;
}

static std::wstring menu_youtube_file() {
    return (g_data_dir.empty() ? g_dir : g_data_dir) + L"\\youtube.txt";
}

struct MenuYouTubeLinks {
    std::wstring path;
    unsigned long long file_version = 0;
    std::vector<fm::Station> list;
    bool dirty = true;
    unsigned long long retry_at = 0;

    const std::vector<fm::Station> &load() {
        auto next = menu_youtube_file();
        // Same change counter as the upstream watcher. A sharing failure is not an empty list.
        if (path != next) {
            path = std::move(next);
            list.clear();
            dirty = true;
            retry_at = 0;
        }
        const auto now = GetTickCount64();
        if ((dirty || file_version != g_yt_txt_time) && now >= retry_at) {
            bool loaded = false;
            auto current = load_youtube(path, &loaded);
            if (loaded) {
                list = std::move(current);
                file_version = g_yt_txt_time;
                dirty = false;
            } else {
                retry_at = now + 500;
            }
        }
        return list;
    }
};
static MenuYouTubeLinks g_menu_youtube;

// Write the file once. The same upstream watcher applies this and external edits to sources.
static void menu_youtube_changed() {
    g_menu_youtube.dirty = true;
    g_menu_youtube.retry_at = 0;
    g_yt_txt_check = 0;
    g_yt_txt_time = 0;
}

std::string add_youtube_link_from_menu(const std::string &copied) {
    const auto url = fm::menu::link_url(copied);
    if (url.size()>2048 || fm::menu::youtube_identity(url).empty())
        return "Copy a YouTube or YouTube Music video or playlist link first.";
    const auto path = menu_youtube_file();
    std::string before, err;
    if (!fm::menu::read_file(path, before))
        return "Could not load your YouTube links.";
    if (fm::menu::without_link(before, url) != before)
        return "That YouTube link is already saved.";
    if (!g_yt_station.count(youtube_key(url)) && !can_add_nonlocal_source())
        return "Source limit reached.\n\nRemove an unused source, restart the game and add the link again.";
    const char *eol = before.find('\n') == before.npos || before.find("\r\n") != before.npos ? "\r\n" : "\n";
    std::string next = before;
    if (!next.empty() && next.back() != '\n') next += eol;
    next += url + eol;
    if (!fm::menu::replace_file(path, before, next, err)) return err;
    menu_youtube_changed();
    return "Link added. Checking it now.";
}

template<class Queue>
std::string retry_youtube_link(const std::string &url,Queue queue) {
    const auto key=youtube_key(url);
    bool ok=false;
    const auto current=load_youtube(menu_youtube_file(),&ok);
    if (!ok) return "Could not load your YouTube links.";
    auto it=std::find_if(current.begin(),current.end(),[&](const auto &s){return youtube_key(s.url)==key;});
    if (it==current.end()) return "This link is no longer in your list.";
    if (youtube_status(key)!="Failed") return "Only failed links need to be retried.";
    if (!g_yt_station.count(key) && !can_add_nonlocal_source())
        return "Source limit reached.\n\nRemove an unused source and restart the game.";
    queue(*it);
    return "Checking the link again.";
}

// Coalesce holds, including the wheel's first 450 ms repeat delay. Before
// Settings reads its snapshot and on clean shutdown, drain both fields now.
void VolumeSaves::flush(uint64_t now,bool force){
    auto persist=[&](Pending& pending,const char* key,int saved,int live){
        if(!pending.due || (!force && now<pending.due))return;
        if(saved==live){pending={};return;}
        const auto err=save_option(*fm::menu::field(key),std::to_string(saved),std::to_string(live));
        if(err.empty())return; // save_option also clears a superseded queued edit.
        logf("custom-radio: %s not saved: %s",key,err.c_str());
        // Never keep trying over an external change, or while Settings owns the file.
        if(!force && err!=outside_edit && ++pending.failures<=2)
            pending.due=now+1500;
        else pending={};
    };
    persist(custom,"volume",g_cfg.volume,g_engine.volume());
    persist(builtin,"game_radio_volume",g_cfg.game_radio_volume,g_game_vol);
}

#include "menu_local_files.inc"
// Local radio: the station list (radio-stations.txt), turned on and off from the menu, and
// "Find stations near me", which runs on its own thread (it waits on the internet).
static std::mutex g_radio_find_mu;
static bool g_radio_find_busy = false, g_radio_find_done = false;
static std::string g_radio_find_msg;
static std::wstring radio_stations_path() { return g_dir + L"\\radio-stations.txt"; }
static bool replace_text_file(const std::wstring &path, const std::string &text) {
    const auto tmp = path + L".tmp";
    FILE *f = _wfopen(tmp.c_str(), L"wb");
    if (!f) return false;
    const bool wrote = fwrite(text.data(), 1, text.size(), f) == text.size();
    if (fclose(f) != 0 || !wrote || !MoveFileExW(tmp.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING)) {
        DeleteFileW(tmp.c_str());
        return false;
    }
    return true;
}
static void radio_find_thread(std::string city) {
    std::vector<fm::FoundStation> found;
    std::string place;
    std::string msg = fm::radio_find_near(city, found, place);
    if (msg.empty()) {
        const auto path = radio_stations_path();
        write_text_if_missing(path, kDefaultRadioStations);
        std::string text;
        read_text(path, text);
        int on_now = 0;
        for (const auto &s : fm::radio_file_parse(text)) on_now += s.on ? 1 : 0;
        // Each station that is on takes a source on Custom. Start a handful on, and leave the rest
        // for the player to pick (Spotify stays the first source either way).
        int added = 0;
        const auto next = fm::radio_file_merge(text, found, place, std::max(0, 12 - on_now), added);
        if (!added) msg = "No new stations near " + place + ". Your list already has them.";
        else if (!replace_text_file(path, next)) msg = "Found stations, but could not save radio-stations.txt.";
        else msg = "Added " + std::to_string(added) + " stations near " + place +
                   ". Turn on the ones you want, then restart the game.";
        logf("custom-radio: local radio search found %zu station(s), %d new", found.size(), added);
    } else {
        logf("custom-radio: local radio search: %s", msg.c_str());
    }
    std::lock_guard<std::mutex> lk(g_radio_find_mu);
    g_radio_find_msg = msg;
    g_radio_find_busy = false;
    g_radio_find_done = true;
}

void setup_radio_menu() {
    auto &a = g_menu.act;
    a.load = [](auto &m) {
        volume_saves.flush(GetTickCount64(),true);
        std::string t;
        if (!fm::menu::read_file(g_dir + L"\\radio.ini", t))
            return false;
        m = fm::menu::values(t);
        return true;
    };
    a.save = save_option;
    a.save_batch = save_options;
    a.audio = [] {
        using fm::menu::AudioPath;
        if (g_game_sound) return AudioPath::game;
        if (g_game_sound_tries > 0) return AudioPath::starting;
        return g_cfg.wheel_mode && g_cfg.game_sound ? AudioPath::fallback : AudioPath::compatibility;
    };
    a.spotify_capture_failed = fm::spotcap_failed;
    a.xbox_prompts=xbox_names;
    a.pad_label=[](const std::string &value){return pad_name(parse_pad(value));};
    a.paste = clipboard_text;
    a.local_files=[] {return menu_local_files(g_dir);};
    a.prepare_local_move=[](const std::string &path) {return prepare_local_move(g_dir,path);};
    a.folder = []() -> std::string {
        auto folder = g_dir + L"\\music";
        DWORD attr = GetFileAttributesW(folder.c_str());
        if (attr == INVALID_FILE_ATTRIBUTES || !(attr & FILE_ATTRIBUTE_DIRECTORY))
            return "Music folder not found.";
        auto result = ShellExecuteW(nullptr, L"open", folder.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
        return (INT_PTR)result > 32 ? "Opened your music folder." : "Could not open the music folder.";
    };
    a.radio_stations = []() -> std::string {
        const auto path = g_dir + L"\\radio-stations.txt";
        write_text_if_missing(path, kDefaultRadioStations);
        auto result = ShellExecuteW(nullptr, L"open", L"notepad.exe", (L"\"" + path + L"\"").c_str(), nullptr, SW_SHOWNORMAL);
        return (INT_PTR)result > 32 ? "Opened your radio station list. Save it, then restart the game."
                                    : "Could not open radio-stations.txt.";
    };
    a.radio_list = [] {
        std::vector<fm::menu::RadioEntry> out;
        const auto path = radio_stations_path();
        write_text_if_missing(path, kDefaultRadioStations);
        std::string text;
        read_text(path, text);
        for (auto &s : fm::radio_file_parse(text))
            out.push_back({s.name, s.url, s.genre == "none" || s.genre == "any" ? std::string() : s.genre, s.on});
        return out;
    };
    a.radio_set = [](const std::string &url, bool on) -> std::string {
        std::lock_guard<std::mutex> lk(g_radio_find_mu);
        if (g_radio_find_busy) return "Still searching. Try again in a moment.";
        const auto path = radio_stations_path();
        std::string text;
        if (!read_text(path, text)) return "Could not open radio-stations.txt.";
        bool found = false, already = false;
        for (const auto &s : fm::radio_file_parse(text))
            if (s.url == url) { found = true; already = s.on == on; break; }
        if (!found) return "This station is no longer in the list. Refresh the list.";
        if (!already && !replace_text_file(path, fm::radio_file_set(text, url, on)))
            return "Could not save radio-stations.txt.";
        return on ? "On. Restart the game to hear it as a Custom source."
                  : "Off. Restart the game to remove it from Custom.";
    };
    a.radio_find = []() -> std::string {
        const std::string city = trim(g_cfg.radio_city);
        if (city.empty()) return "Type your city first: select Your city, just below Local Radio.";
        {
            std::lock_guard<std::mutex> lk(g_radio_find_mu);
            if (g_radio_find_busy) return "Still searching...";
            g_radio_find_busy = true;
            g_radio_find_done = false;
        }
        std::thread(radio_find_thread, city).detach();
        return "Searching for stations near " + city + "...";
    };
    a.radio_find_done = [](std::string &msg) -> bool {
        std::lock_guard<std::mutex> lk(g_radio_find_mu);
        if (!g_radio_find_done) return false;
        g_radio_find_done = false;
        msg = g_radio_find_msg;
        return true;
    };
    a.add = [] { return add_youtube_link_from_menu(clipboard_text()); };
    a.links = [] {
        std::vector<std::pair<std::string, std::string>> result;
        for (const auto &s : g_menu_youtube.load()) {
            std::string label = narrow(s.name);
            auto found = g_yt_station.find(youtube_key(s.url));
            const bool active = found != g_yt_station.end() && found->second >= 0 &&
                found->second < (int)g_engine.station_count() && !g_engine.station_off(found->second);
            if (active) label = narrow(g_engine.station_name(found->second));
            if (label.empty()) label = s.url;
            // load_youtube reads youtube.txt only. Plex can use the same playback machinery but is not in this list.
            result.emplace_back(s.url, std::move(label));
        }
        return result;
    };
    a.link_status=[](const std::string &url){return youtube_status(youtube_key(url));};
    a.retry=[](const std::string &url){return retry_youtube_link(url,[](const fm::Station &s){queue_youtube_read(s,true);});};
    a.remove = [](const std::string &url) -> std::string {
        const auto path = menu_youtube_file();
        std::string before, err;
        if (!fm::menu::read_file(path, before))
            return "Could not load your YouTube links.";
        const auto normalized = fm::menu::link_url(url);
        if (normalized.empty()) return "This entry can be edited directly in youtube.txt.";
        auto next = fm::menu::without_link(before, normalized);
        if (next == before) return "This link has changed or was removed. Refresh the list.";
        if (!fm::menu::replace_file(path, before, next, err)) return err;
        menu_youtube_changed();
        return "Link removed. Downloaded music was kept.";
    };
}
#include "menu_native_input.inc"

// radio_finder.hpp  --  "Find stations near me" for local radio (radio-stations.txt).
//
// The city typed in Settings is looked up with Open-Meteo's free geocoding service, then Radio Browser
// (a free, community list of internet radio streams) is asked for stations near that place. The
// results are added to radio-stations.txt, where each station can be turned on or off from the menu.
#pragma once

#include <string>
#include <vector>

namespace fm {

struct FoundStation {
    std::string name, url, genre;   // genre: a game genre key (e.g. "pop"), or empty
    int clicks = 0;                 // how popular the station is on Radio Browser
};

// One station line of radio-stations.txt. Off stations are kept as "#off Name=URL | genre".
struct StationLine {
    std::string name, url, genre;
    bool on = true;
};

// The game genre that fits a station's Radio Browser tags (comma separated) and name, or "".
std::string radio_genre_for(const std::string& tags, const std::string& name);
// A short station name for the wheel ("CXYZ-FM \"Wave 99.9\" Springfield" -> "Wave 99.9").
std::string radio_clean_name(const std::string& name);

// The stations in radio-stations.txt, on and off.
std::vector<StationLine> radio_file_parse(const std::string& text);
// The file with the station at this address turned on or off. Unchanged when it isn't there.
std::string radio_file_set(const std::string& text, const std::string& url, bool on);
// The file with the found stations that aren't in it yet added at the end. The `on_count` most popular
// new stations that have a genre start on, the others start off. `added` = how many were added.
std::string radio_file_merge(const std::string& text, const std::vector<FoundStation>& found,
                             const std::string& place, int on_count, int& added);

// Looks the city up and asks for stations near it (blocking: call it on its own thread).
// Returns "" on success (place = the place it found, e.g. "Springfield, Illinois, United States"),
// otherwise a short message for the menu.
std::string radio_find_near(const std::string& city, std::vector<FoundStation>& out, std::string& place);

} // namespace fm

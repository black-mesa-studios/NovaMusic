// NovaMusic - application entry point.
//
// Window layout:
//
//   +-----------+--------------------------------+--------------+
//   |           |                                |              |
//   |  sidebar  |          page content          | current song |
//   |           |                                |    bar       |
//   |           |                                |              |
//   +-----------+--------------------------------+--------------+
//   |                     now playing bar                       |
//   +-----------------------------------------------------------+
//
// File organization:
//   1. Includes
//   2. Layout constants and theme colors
//   3. Shared UI state (widgets and flags used by the callbacks)
//   4. Image download and search job helpers
//   5. Layout / page helpers and shared widget styles
//   6. Event handlers and button callbacks
//   7. main(): builds the widget tree and runs the app

// ---------------------------------------------------------------------------
// 1. Includes
// ---------------------------------------------------------------------------
#include <SDL3/SDL.h>
#include <curl/curl.h>
#include <mesasource.hpp>
#include <nyuGUI.hpp>

#define MINIAUDIO_IMPLEMENTATION
#include <miniaudio.h>

#include <algorithm>
#include <atomic>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

// ---------------------------------------------------------------------------
// 2. Layout constants and theme colors
// ---------------------------------------------------------------------------

// Minimum / maximum widths for the resizable panels (pixels).
const int MIN_SIDEBAR_W = 150;
const int MAX_SIDEBAR_W = 400;
const int MIN_SONGBAR_W = 220;
const int MAX_SONGBAR_W = 500;

// The page content must always keep at least this much horizontal room.
const int MIN_PAGE_W = 300;

// Height of one row in the search results list (pixels).
const int SEARCH_RESULT_HEIGHT = 60;

// Resource locations, resolved at startup so the app also works from an
// AppImage or a system-wide install (see init_paths below).
std::filesystem::path assetRoot = ".";
std::string fontPath            = "fonts/";
std::string iconPath            = "icons/";
std::filesystem::path cacheDir  = "cache/images";
std::filesystem::path tracksDir = "cache/tracks";
std::string slash               = "/";
std::string image_file_format   = ".jpg";
std::string music_file_format   = ".mp3";

// Theme colors used throughout the interface.
const HexColor primaryColor            = fromHexRGB(0x4C8DFF);
const HexColor pressedColor            = fromHexRGB(0xFFFFFF);
const HexColor hoveredColor            = fromHexRGB(0x888888);
const HexColor backgroundColor         = fromHexRGB(0x14161a);
const HexColor lineColor               = fromHexRGB(0x3a4048);
const HexColor sidebarHover            = fromHexRGB(0x232a35);
const HexColor desaturated             = fromHexRGB(0x98a1ad);
const HexColor timelineBackgroundColor = fromHexRGB(0xAAAAAA);
const HexColor transparentBackground   = fromHexRGBA(0);
const HexColor selectedColor           = fromHexRGBA(0xFFFFFF88);

std::string sources[] = {"youtube", "soundcloud"};

// ---------------------------------------------------------------------------
// 3. Shared UI state
//
// These widgets live outside main() because the event handlers below need to
// read and update them. Widgets local to main() only are declared there.
// ---------------------------------------------------------------------------

// Main window handle, grabbed from the Root widget during startup and used by
// the update / mouse handlers to query the current window size.

// Vertical dividers and the two resizable panels.
Widget sidebar;
Widget currentSongBar;
Widget line;
Widget line2;

Widget timelineColorWidget;

// Play button artwork. Only one of these two icons is visible at a time.
ImageLabel play_button_paused_image;
ImageLabel play_button_playing_image;

// current song bar widgets
ImageLabel album_cover;

// Invisible strips used to drag the sidebar and current song bar edges.
TextButton sidebar_resize_hitbox;
TextButton currentSongBar_resize_hitbox;
TextButton timeline;
bool scrubbing = false;
float scrubFraction = 0.0f; // 0.0 = start, 1.0 = end

TextLabel title_big;
TextLabel artist_big;
TextLabel fullTime;
TextLabel currentTime;
// Search input and its scrollable result list (on the Home page).
TextInput search_bar;
ScrollingFrame search_results;

SDL_Window* window = nullptr;

// initialize the miniaudio engine
ma_engine engine;
ma_sound currentSound;
int currentSongFullTime = 0;
bool soundInitialized = false;
std::mutex audioMutex;

// Window dimensions, refreshed every frame.
int width  = 0;
int height = 0;

// Playback / search UI state.
bool looped               = false;
bool playing              = false;
bool searchResultsVisible = false;

float masterVolume = 0.5f;

void on_volume_change(float v) {
    std::lock_guard<std::mutex> lock(audioMutex);

    masterVolume = v;

    if (soundInitialized) {
        ma_sound_set_volume(&currentSound, masterVolume);
    }
}

void on_play_button_press() {
    std::lock_guard<std::mutex> lock(audioMutex);

    if (!soundInitialized) return;

    if (playing) {
        ma_sound_stop(&currentSound);
        playing = false;
    } else {
        ma_sound_start(&currentSound);
        playing = true;
    }

    play_button_playing_image.setVisible(playing);
    play_button_paused_image.setVisible(!playing);
}

std::string formatTime(float duration) {
    int totalSeconds = static_cast<int>(duration);

    std::ostringstream ss;
    ss << totalSeconds / 60 << ":"
       << std::setfill('0') << std::setw(2) << totalSeconds % 60;

    return ss.str();
}

// the list of tracks in queue

std::vector<ms::SearchResult> tracks_queue;
unsigned int track_number = 0;

void reload_track() {
    if (tracks_queue.empty()) {
        std::cerr << "Track queue is empty!\n";
        return;
    }

    track_number %= tracks_queue.size();
    ms::SearchResult track = tracks_queue.at(track_number);

    std::filesystem::path path =
        tracksDir / (track.id + music_file_format);

    if (!std::filesystem::exists(path)) {
        std::cerr << "Audio file does not exist: "
                  << path << "\n";
        return;
    }

    ma_result result;
    float length = 0.0f;
    {
        std::lock_guard<std::mutex> lock(audioMutex);

        if (soundInitialized) {
            ma_sound_uninit(&currentSound);
            soundInitialized = false;
        }

        result = ma_sound_init_from_file(
            &engine,
            path.c_str(),
            0,
            nullptr,
            nullptr,
            &currentSound
        );

        if (result != MA_SUCCESS) {
            std::cerr << "Failed to load audio: "
                      << result << "\n";

            playing = false;
            return;
        }

        soundInitialized = true;

        ma_sound_set_volume(&currentSound, masterVolume);
        result = ma_sound_start(&currentSound);

        if (result != MA_SUCCESS) {
            std::cerr << "Failed to start audio: "
                      << result << "\n";

            ma_sound_uninit(&currentSound);
            soundInitialized = false;
            playing = false;
            return;
        }

        playing = true;

        ma_sound_get_length_in_seconds(&currentSound, &length);
        currentSongFullTime = static_cast<int>(length);
    }

    album_cover.setImage(
        (cacheDir / track.id).string() + image_file_format
    );

    artist_big.setText(track.artist);
    title_big.setText(track.title);

    fullTime.setText(formatTime(length));

    play_button_playing_image.setVisible(playing);
    play_button_paused_image.setVisible(!playing);
}

// the button for repeating the track
TextButton repeatButton;
void on_repeatButton_pressed() {
    looped = !looped;
    if (looped) {
        repeatButton.setBackgroundColor(selectedColor)
        .setHoverColor(selectedColor);
    } else {
        repeatButton.setBackgroundColor(transparentBackground)
        .setHoverColor(transparentBackground);
    }
}

// Current panel widths (kept in sync while the user drags a resize handle).
int sidebarWidth = 200;
int songBarWidth = 250;

// One content page per sidebar navigation button.
std::vector<std::unique_ptr<Widget>> sidebar_pages;

// A search result plus the local path of its downloaded cover image.
struct CachedSearchResult {
    ms::SearchResult track;
    std::string cover_path;
};

// A single search request running on a background thread. Results are filled
// in by the worker and consumed by poll_search_jobs().
struct SearchJob {
    unsigned id = 0;
    std::string query;
    std::vector<CachedSearchResult> items;
    std::atomic<bool> done{false};
    std::thread thread;
};

// In-flight search jobs. Guarded by search_jobs_mutex.
std::vector<std::unique_ptr<SearchJob>> search_jobs;
std::mutex search_jobs_mutex;
unsigned latest_search_id = 0;

// Widgets backing the current search results. They are kept alive here so the
// list can be rebuilt safely when a new search finishes.
std::vector<std::unique_ptr<Widget>> search_result_widgets;
std::vector<std::unique_ptr<Widget>> search_result_lines;
std::vector<std::unique_ptr<TextLabel>> search_result_labels;
std::vector<std::unique_ptr<TextLabel>> search_result_artist_labels;
std::vector<std::unique_ptr<ImageLabel>> search_result_covers;

std::vector<std::unique_ptr<TextLabel>> sidebar_labels;

// ---------------------------------------------------------------------------
// 4. Image download and search job helpers
// ---------------------------------------------------------------------------

// libcurl write callback: streams received bytes into an output file stream.
static size_t write_to_file(void* ptr, size_t size, size_t nmemb, void* stream) {
    auto* out = static_cast<std::ofstream*>(stream);
    std::streamsize total_bytes = static_cast<std::streamsize>(size * nmemb);
    out->write(static_cast<const char*>(ptr), total_bytes);
    return out->good() ? static_cast<size_t>(total_bytes) : 0;
}

// Downloads url into output_path. Returns true on a successful HTTP 2xx
// response; on failure the partial file is removed.
bool download_image(const std::string& url, const std::string& output_path) {
    if (url.empty()) {
        return false;
    }

    CURL* curl = curl_easy_init();
    if (!curl) {
        std::cerr << "Failed to initialize libcurl\n";
        return false;
    }

    std::ofstream out(output_path, std::ios::binary);
    if (!out.is_open()) {
        std::cerr << "Failed to open output file: " << output_path << "\n";
        curl_easy_cleanup(curl);
        return false;
    }

    // Configure the request: URL, sink, redirects, user agent and timeout.
    curl_easy_setopt(curl, CURLOPT_URL, url.c_str());
    curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, write_to_file);
    curl_easy_setopt(curl, CURLOPT_WRITEDATA, &out);
    curl_easy_setopt(curl, CURLOPT_FOLLOWLOCATION, 1L);
    curl_easy_setopt(curl, CURLOPT_USERAGENT, "Mozilla/5.0");
    curl_easy_setopt(curl, CURLOPT_TIMEOUT, 30L);

    CURLcode res = curl_easy_perform(curl);
    long http_code = 0;
    curl_easy_getinfo(curl, CURLINFO_RESPONSE_CODE, &http_code);

    curl_easy_cleanup(curl);
    out.close();

    if (res != CURLE_OK) {
        std::cerr << "Download error: " << curl_easy_strerror(res) << "\n";
        std::filesystem::remove(output_path);
        return false;
    }

    if (http_code < 200 || http_code >= 300) {
        std::filesystem::remove(output_path);
        return false;
    }

    return true;
}

// Starts a search on a background thread and registers the job. The worker
// also downloads any cover images that are not already cached.
void start_search(const std::string& query) {
    auto job = std::make_unique<SearchJob>();
    job->query = query;

    // Assign a monotonically increasing id so stale results can be ignored.
    {
        std::lock_guard<std::mutex> lock(search_jobs_mutex);
        job->id = ++latest_search_id;
    }

    SearchJob* raw = job.get();
    job->thread = std::thread([raw]() {
        try {
            std::error_code ec;
            std::filesystem::create_directories(cacheDir, ec);

            // Run the actual search, then cache each cover image locally.
            std::vector<ms::SearchResult> found;

            std::vector<ms::SearchResult> yt_results = ms::search_youtube(raw->query);
            std::vector<ms::SearchResult> sc_results = ms::search_soundcloud(raw->query);

            found.insert(found.end(), yt_results.begin(), yt_results.end());
            found.insert(found.end(), sc_results.begin(), sc_results.end());

            raw->items.reserve(found.size());

            for (const auto& track : found) {
                const std::filesystem::path cover_path = cacheDir / (track.id + ".jpg");
                bool ok = std::filesystem::exists(cover_path, ec) ||
                          download_image(track.cover_url, cover_path.string());
                raw->items.push_back(CachedSearchResult{
                    track,
                    ok ? cover_path.string() : std::string{}
                });
            }
        } catch (const std::exception& e) {
            std::cerr << "search/download failed: " << e.what() << "\n";
        } catch (...) {
            std::cerr << "search/download failed: unknown error\n";
        }
        raw->done.store(true, std::memory_order_release);
    });

    std::lock_guard<std::mutex> lock(search_jobs_mutex);
    search_jobs.push_back(std::move(job));
}

// Removes widgets from the previous search results and resets the scroll area.
void clear_search_results() {
    search_result_lines.clear();
    search_result_artist_labels.clear();
    search_result_labels.clear();
    search_result_covers.clear();
    search_result_widgets.clear();
    search_results.setCanvasSize(Dim{1.0f}, Dim{0, 0});
}

// Builds one row per search result: cover, title, artist and a separator line.
void populate_search_results(const std::vector<CachedSearchResult>& items) {
    clear_search_results();

    for (size_t i = 0; i < items.size(); ++i) {
        const ms::SearchResult& track = items[i].track;
        const std::string& cover_output_path = items[i].cover_path;

        // Row container, stacked vertically inside the scroll area.
        auto track_widget = std::make_unique<TextButton>();

        auto on_button_press = [track]() {
            std::thread([track]() {
                if (!std::filesystem::exists(static_cast<std::string>(tracksDir / (track.id + music_file_format)))) {
                    ms::download(track);
                }
                tracks_queue.push_back(track);
                track_number = tracks_queue.size() - 1;
                reload_track();

            }).detach();
        };

        track_widget->setSize(Dim{1.0f}, Dim{0, SEARCH_RESULT_HEIGHT})
            .setPosition(Dim{0}, Dim{0, static_cast<int>(SEARCH_RESULT_HEIGHT * i)})
            .setBackgroundColor(transparentBackground)
            .setOnClick(on_button_press)
            .setParent(&search_results);

        // Song title (upper half of the row).
        auto track_name = std::make_unique<TextLabel>();
        track_name->setSize(Dim{1.0f, -(SEARCH_RESULT_HEIGHT + 5)}, Dim{0.5f})
            .setPosition(Dim{0, SEARCH_RESULT_HEIGHT + 5}, Dim{0.5f, -SEARCH_RESULT_HEIGHT / 2})
            .setText(track.title)
            .setTextColor(pressedColor)
            .setBackgroundColor(transparentBackground)
            .setFontFile(fontPath + "LibraryWidget.ttf")
            .setAlign("left")
            .setParent(track_widget.get());

        // Artist name (lower half of the row).
        auto track_artist = std::make_unique<TextLabel>();
        track_artist->setSize(Dim{1.0f, -(SEARCH_RESULT_HEIGHT + 5)}, Dim{0.5f})
            .setPosition(Dim{0, SEARCH_RESULT_HEIGHT + 5}, Dim{1.0f, -SEARCH_RESULT_HEIGHT / 2})
            .setText(track.artist)
            .setTextColor(pressedColor)
            .setBackgroundColor(transparentBackground)
            .setFontFile(fontPath + "LibraryWidget.ttf")
            .setAlign("left")
            .setParent(track_widget.get());

        // Cover thumbnail on the left edge.
        auto track_cover = std::make_unique<ImageLabel>();
        track_cover->setSize(Dim{0, SEARCH_RESULT_HEIGHT}, Dim{0, SEARCH_RESULT_HEIGHT})
            .setPosition(Dim{0, 2}, Dim{0})
            .setImage("icons/DefaultAlbumColor.svg")
            .setParent(track_widget.get());

        // Divider between this row and the next one.
        auto separator = std::make_unique<Widget>();
        separator->setSize(Dim{1.0f}, Dim{0, 1})
            .setPosition(Dim{0}, Dim{1.0f, -1})
            .setBackgroundColor(lineColor)
            .setParent(track_widget.get());

        if (!cover_output_path.empty()) {
            track_cover->setImage(cover_output_path);
        }

        search_result_widgets.push_back(std::move(track_widget));
        search_result_labels.push_back(std::move(track_name));
        search_result_artist_labels.push_back(std::move(track_artist));
        search_result_covers.push_back(std::move(track_cover));
        search_result_lines.push_back(std::move(separator));
    }

    // Make the scroll area tall enough to hold every row.
    search_results.setCanvasSize(
        Dim{1.0f},
        Dim{0, static_cast<int>(items.size() * SEARCH_RESULT_HEIGHT)}
    );
}

// Collects finished jobs and displays the results of the newest search only.
void poll_search_jobs() {
    std::vector<std::unique_ptr<SearchJob>> finished;
    unsigned current_latest = 0;

    {
        std::lock_guard<std::mutex> lock(search_jobs_mutex);
        current_latest = latest_search_id;
        for (auto it = search_jobs.begin(); it != search_jobs.end();) {
            if ((*it)->done.load(std::memory_order_acquire)) {
                finished.push_back(std::move(*it));
                it = search_jobs.erase(it);
            } else {
                ++it;
            }
        }
    }

    for (auto& job : finished) {
        if (job->thread.joinable()) {
            job->thread.join();
        }
        // Skip results from searches that have already been superseded.
        if (job->id == current_latest) {
            populate_search_results(job->items);
        }
    }
}

// Waits for any remaining background searches before the app shuts down.
void join_all_search_jobs() {
    std::vector<std::unique_ptr<SearchJob>> remaining;
    {
        std::lock_guard<std::mutex> lock(search_jobs_mutex);
        remaining = std::move(search_jobs);
    }
    for (auto& job : remaining) {
        if (job->thread.joinable()) {
            job->thread.join();
        }
    }
}

// ---------------------------------------------------------------------------
// 5. Layout / page helpers and shared widget styles
// ---------------------------------------------------------------------------

// Resolves the bundled asset directory and the writable cover cache. Supports
// both a development build (assets next to the binary) and an installed /
// AppImage build (assets in <prefix>/share/novamusic).
void init_paths() {
    std::error_code ec;

    // SDL knows where the executable lives.
    if (const char* base = SDL_GetBasePath()) {
        assetRoot = base;
    }

    const std::filesystem::path installed = assetRoot / ".." / "share" / "novamusic";
    const bool installedLayout = std::filesystem::exists(installed / "fonts", ec);
    if (installedLayout) {
        assetRoot = installed.lexically_normal();
    }

    fontPath = (assetRoot / "fonts").string() + "/";
    iconPath = (assetRoot / "icons").string() + "/";

    // Installed builds store downloaded covers in the per-user data directory;
    // development builds keep the repository-local cache.
    if (installedLayout) {
        if (char* pref = SDL_GetPrefPath("NovaMusic", "NovaMusic")) {
            cacheDir = std::filesystem::path(pref) / "cache" / "images";
            SDL_free(pref);
        }
    }

    std::filesystem::create_directories(cacheDir, ec);
}

// Resizes every page to fill the space between the sidebar, the current song
// bar and the now playing bar.
void update_pages() {
    for (auto& page : sidebar_pages) {
        page->setPosition(Dim{0, sidebarWidth + 1}, Dim{0});
        page->setSize(Dim{1.0f, -(sidebarWidth + 1 + songBarWidth)}, Dim{1.0f, -120});
    }
}

// Shows exactly one page and hides the rest.
void show_page(size_t index) {
    for (size_t i = 0; i < sidebar_pages.size(); ++i) {
        sidebar_pages[i]->setVisible(i == index);
    }
}

// Makes a divider strip invisible but still clickable for dragging.
void style_resize_hitbox(TextButton& hitbox) {
    hitbox.setSize(Dim{0, 8}, Dim{1.0f, -120})
        .setBackgroundColor(transparentBackground)
        .setHoverColor(transparentBackground)
        .setPressedColor(transparentBackground);
}

// Applies the common look of the sidebar navigation buttons.
void style_nav_button(TextButton& button, std::string text) {
    button.setSize(Dim{1.0f, -20}, Dim{0, 30})
        .setAlign("left")
        .setBackgroundColor(backgroundColor)
        .setHoverColor(sidebarHover)
        .setPressedColor(sidebarHover);

    auto buttonTitle = std::make_unique<TextLabel>();

    buttonTitle->setSize(Dim{1.0f}, Dim{1.0f})
        .setPosition(Dim{0, 55}, Dim{0})
        .setFontFile(fontPath + "LibraryWidget.ttf")
        .setBackgroundColor(transparentBackground)
        .setTextColor(pressedColor)
        .setZIndex(10)
        .setText(text)
        .setAlign("left")
        .setParent(&button);

    sidebar_labels.push_back(std::move(buttonTitle));
}

// Applies the common look of the icons shown inside navigation buttons.
void style_nav_icon(ImageLabel& icon, const std::string& image_path) {
    icon.setSize(Dim{0, 50}, Dim{0.8f})
        .setPosition(Dim{0, 0}, Dim{0.1f})
        .setScaleMode("fit")
        .setBackgroundColor(transparentBackground)
        .setImage(image_path);
}

// ---------------------------------------------------------------------------
// 6. Event handlers and button callbacks
// ---------------------------------------------------------------------------

// Sidebar navigation: each button selects one content page.
void on_home_press()     { show_page(0); }
void on_plugins_press()  { show_page(1); }
void on_themes_press()   { show_page(2); }
void on_settings_press() { show_page(3); }

// Toggles playback state and swaps the play / pause icon.

// Called once per frame by the GUI framework.
void seek_to_fraction(float fraction) {
    std::lock_guard<std::mutex> lock(audioMutex);
    if (!soundInitialized) return;

    ma_uint32 sampleRate = 0;
    ma_uint64 totalFrames = 0;
    if (ma_sound_get_data_format(&currentSound, nullptr, nullptr, &sampleRate, nullptr, 0) != MA_SUCCESS) return;
    if (ma_sound_get_length_in_pcm_frames(&currentSound, &totalFrames) != MA_SUCCESS) return;

    ma_sound_seek_to_pcm_frame(&currentSound, static_cast<ma_uint64>(fraction * totalFrames));

    if (playing) ma_sound_start(&currentSound);
}

void on_update() {
    SDL_GetWindowSize(window, &width, &height);

    poll_search_jobs();

    if (sidebar_resize_hitbox.pressed_) {
        line.setBackgroundColor(pressedColor);
    } else if (sidebar_resize_hitbox.hovered_) {
        line.setBackgroundColor(hoveredColor);
    } else {
        line.setBackgroundColor(lineColor);
    }

    if (currentSongBar_resize_hitbox.pressed_) {
        line2.setBackgroundColor(pressedColor);
    } else if (currentSongBar_resize_hitbox.hovered_) {
        line2.setBackgroundColor(hoveredColor);
    } else {
        line2.setBackgroundColor(lineColor);
    }

    search_results.setVisible(searchResultsVisible);

        float position = 0.0f;
    ma_sound_get_cursor_in_seconds(&currentSound, &position);

    if (timeline.pressed_ && currentSongFullTime > 0) {
        float mouseX = 0.0f;
        SDL_GetMouseState(&mouseX, nullptr);

        const float barX = width * 0.3f;
        const float barW = width * 0.4f;

        scrubbing = true;
        scrubFraction = std::clamp((mouseX - barX) / barW, 0.0f, 1.0f);
    } else if (scrubbing) {
        scrubbing = false;
        seek_to_fraction(scrubFraction);
        position = scrubFraction * currentSongFullTime;
    }

    if (scrubbing) {
        position = scrubFraction * currentSongFullTime;
    }

    float progress = 0.0f;
    if (currentSongFullTime > 0) {
        progress = std::clamp(position / currentSongFullTime, 0.0f, 1.0f);
    }

    currentTime.setText(formatTime(position));
    timelineColorWidget.setSize(Dim{progress}, Dim{1.0f});
}

void on_next_button_pressed() {
    track_number++;
    reload_track();
}

void on_back_button_pressed() {
    if (tracks_queue.empty()) return;

    track_number = (track_number + tracks_queue.size() - 1)
                   % tracks_queue.size();

    reload_track();
}

// Handles dragging of the two panel resize handles.
void on_mouse_move(float x, float) {
    if (sidebar_resize_hitbox.pressed_) {
        // Keep the page area at least MIN_PAGE_W wide.
        int maxW = std::max(MIN_SIDEBAR_W,
                   std::min(MAX_SIDEBAR_W, width - songBarWidth - MIN_PAGE_W));
        sidebarWidth = std::clamp((int)x, MIN_SIDEBAR_W, maxW);

        line.setPosition(Dim{0, sidebarWidth}, Dim{0});
        sidebar.setSize(Dim{0, sidebarWidth}, Dim{1.0f});
        sidebar_resize_hitbox.setPosition(Dim{0, sidebarWidth - 4}, Dim{0});
        update_pages();
    }

    if (currentSongBar_resize_hitbox.pressed_) {
        SDL_GetWindowSize(window, &width, &height);
        int maxW = std::max(MIN_SONGBAR_W,
                   std::min(MAX_SONGBAR_W, width - sidebarWidth - MIN_PAGE_W));
        songBarWidth = std::clamp(width - (int)x, MIN_SONGBAR_W, maxW);

        currentSongBar.setSize(Dim{0, songBarWidth}, Dim{1.0f});
        currentSongBar.setPosition(Dim{1, -songBarWidth}, Dim{0});
        currentSongBar_resize_hitbox.setPosition(Dim{1, -songBarWidth - 4}, Dim{0});
        update_pages();
    }
}

// Handles the keyboard shortcuts used by the search UI.
void on_key_press(SDL_KeyboardEvent e) {
    if (!e.down) return;

    // Escape closes the search result overlay.
    if (e.key == SDLK_ESCAPE) {
        searchResultsVisible = false;
        return;
    }

    // Enter in the search box starts a new search.
    if (e.key == SDLK_RETURN && search_bar.focused_) {
        clear_search_results();
        searchResultsVisible = true;

        std::string query = search_bar.text;
        start_search(query);
    }
}

// ---------------------------------------------------------------------------
// 7. main(): build the widget tree and run the app
// ---------------------------------------------------------------------------
int main() {
    // initialize miniaudio

    if (ma_engine_init(nullptr, &engine) != MA_SUCCESS) {
        std::cerr << "Failed to initialize audio engine\n";
        return -1;
    }

    // ---- Runtime setup ---------------------------------------------------
    SDL_SetHint(SDL_HINT_APP_ID, "novamusic");

    Root app;
    window = app.window;

    const std::string windowIconPath = "./assets/novamusic.png";
    SDL_Surface* winIcon = SDL_LoadPNG(windowIconPath.c_str());
    if (!winIcon) {
       std::cerr << "Failed to load window icon '" << windowIconPath << "': " << SDL_GetError() << '\n';
    } else {
       if (!SDL_SetWindowIcon(window, winIcon)) {
           std::cerr << "Failed to set window icon: " << SDL_GetError() << '\n';
       }
       SDL_DestroySurface(winIcon);
    }

    // Resolve bundled fonts/icons and create the cover cache directory.
    init_paths();

    app.setBackgroundColor(backgroundColor)
        .setOnUpdate(on_update)
        .setOnMouseMove(on_mouse_move)
        .setOnKeyPress(on_key_press)
        .setTitle("Nova Music");

    // ---- Sidebar container and its right-hand divider --------------------
    sidebar.setSize(Dim{0, sidebarWidth}, Dim{1.0f})
        .setParent(&app)
        .setBackgroundColor(backgroundColor);

    line.setSize(Dim{0, 1}, Dim{1.0f})
        .setPosition(Dim{0, sidebarWidth}, Dim{0})
        .setZIndex(0)
        .setParent(&app)
        .setBackgroundColor(lineColor);

    // Invisible grab strip on the sidebar edge.
    sidebar_resize_hitbox.setPosition(Dim{0, sidebarWidth - 4}, Dim{0})
        .setParent(&app);
    style_resize_hitbox(sidebar_resize_hitbox);

    // ---- Current song bar (right panel) ----------------------------------
    currentSongBar.setSize(Dim{0, songBarWidth}, Dim{1.0f})
        .setParent(&app)
        .setBackgroundColor(backgroundColor)
        .setZIndex(1)
        .setPosition(Dim{1, -songBarWidth}, Dim{0});

    // Invisible grab strip on the current song bar edge.
    currentSongBar_resize_hitbox.setPosition(Dim{1, -(songBarWidth + 4)}, Dim{0})
        .setZIndex(10)
        .setParent(&app);
    style_resize_hitbox(currentSongBar_resize_hitbox);

    // Thin divider between the page area and the current song bar.
    line2.setSize(Dim{0, 1}, Dim{1.0f})
        .setPosition(Dim{0, 0}, Dim{0})
        .setParent(&currentSongBar)
        .setBackgroundColor(lineColor);

    // Album art, title, artist, album and year.
    album_cover.setSize(Dim{0.9f}, Dim{0, 220})
        .setPosition(Dim{0.05f}, Dim{0, 11})
        .setImage(iconPath + "DefaultAlbumColor.svg")
        .setScaleMode(ScaleMode::Fit)
        .setBackgroundColor(backgroundColor)
        .setParent(&currentSongBar);

    title_big.setSize(Dim{0.9f}, Dim{0, 50})
        .setPosition(Dim{0.05f}, Dim{0, 245})
        .setText("Title")
        .setFontSize(30)
        .setAlign("left")
        .setFontFile(fontPath + "LibraryWidget.ttf")
        .setBackgroundColor(transparentBackground)
        .setParent(&currentSongBar);

    Widget line3;
    line3.setSize(Dim{0.9f}, Dim{0, 1})
        .setPosition(Dim{0.05f}, Dim{0, 290})
        .setParent(&currentSongBar)
        .setBackgroundColor(lineColor);

    artist_big.setSize(Dim{0.9f}, Dim{0, 25})
        .setPosition(Dim{0.05f}, Dim{0, 293})
        .setText("Artist")
        .setFontSize(20)
        .setAlign("left")
        .setTextColor(desaturated)
        .setFontFile(fontPath + "Italics.ttf")
        .setBackgroundColor(transparentBackground)
        .setParent(&currentSongBar);

    Widget line4;
    line4.setSize(Dim{0.9f}, Dim{0, 1})
        .setPosition(Dim{0.05f}, Dim{0, 320})
        .setParent(&currentSongBar)
        .setBackgroundColor(lineColor);

    TextButton album_big;
    album_big.setSize(Dim{0.9f}, Dim{0, 25})
        .setPosition(Dim{0.05f}, Dim{0, 323})
        .setText("Album")
        .setFontSize(20)
        .setAlign("left")
        .setTextColor(desaturated)
        .setFontFile(fontPath + "Italics.ttf")
        .setBackgroundColor(transparentBackground)
        .setParent(&currentSongBar);

    Widget line5;
    line5.setSize(Dim{0.9f}, Dim{0, 1})
        .setPosition(Dim{0.05f}, Dim{0, 350})
        .setParent(&currentSongBar)
        .setBackgroundColor(lineColor);

    TextLabel year_big;
    year_big.setSize(Dim{0.9f}, Dim{0, 50})
        .setPosition(Dim{0.05f}, Dim{0, 340})
        .setText("Year")
        .setFontSize(20)
        .setAlign("left")
        .setTextColor(desaturated)
        .setFontFile(fontPath + "Italics.ttf")
        .setBackgroundColor(transparentBackground)
        .setParent(&currentSongBar);

    // ---- Now playing bar (bottom strip) ----------------------------------
    Widget now_playing_bar;
    now_playing_bar.setSize(Dim{1}, Dim{0, 120})
        .setPosition(Dim{0}, Dim{1.0f, -120})
        .setZIndex(2)
        .setBackgroundColor(backgroundColor)
        .setParent(&app);

    Widget timelineBackground;
    timelineBackground.setSize(Dim{0.4f}, Dim{0, 10})
        .setPosition(Dim{0.3f}, Dim{0.75f, -3})
        .setBackgroundColor(timelineBackgroundColor)
        .setParent(&now_playing_bar);

    timelineColorWidget.setBackgroundColor(primaryColor)
        .setPosition(Dim{0.0f}, Dim{0.0f})
        .setSize(Dim{1.0f}, Dim{1.0f})
        .setParent(&timelineBackground);

    timeline.setSize(Dim{1.0f}, Dim{1.0f})
        .setZIndex(3)
        .setBackgroundColor(transparentBackground)
        .setHoverColor(transparentBackground)
        .setPressedColor(transparentBackground)
        .setParent(&timelineBackground);

    currentTime.setText("0:00")
    .setSize(Dim{0, 70}, Dim{0.75f})
        .setPosition(Dim{0.3f, -70}, Dim{0.38f})
        .setBackgroundColor(transparentBackground)
        .setFontFile(fontPath + "Digits.ttf")
        .setFontSize(24)
        .setParent(&now_playing_bar);

    fullTime.setText("0:00")
        .setSize(Dim{0, 70}, Dim{0.75f})
        .setPosition(Dim{0.7f}, Dim{0.38f})
        .setBackgroundColor(transparentBackground)
        .setFontFile(fontPath + "Digits.ttf")
        .setFontSize(24)
        .setParent(&now_playing_bar);

    Widget line6;
    line6.setSize(Dim{1.0f}, Dim{0, 1})
        .setBackgroundColor(lineColor)
        .setParent(&now_playing_bar);

    // Play / pause button in the center of the bar.
    TextButton playButton;
    playButton.setSize(Dim{0, 40}, Dim{0, 40})
        .setPosition(Dim{0.5f, -20}, Dim{0.4f, -20})
        .setOnClick(on_play_button_press)
        .setParent(&now_playing_bar)
        .setZIndex(0)
        .setBackgroundColor(transparentBackground)
        .setHoverColor(transparentBackground)
        .setPressedColor(transparentBackground);

    ImageLabel playImage;
    playImage.setSize(Dim{1.5f}, Dim{1.5f})
        .setPosition(Dim{-0.25f}, Dim{-0.25f})
        .setImage(iconPath + "playImage.svg")
        .setBackgroundColor(transparentBackground)
        .setScaleMode(ScaleMode::Fit)
        .setZIndex(1)
        .setParent(&playButton);

    play_button_playing_image.setImage(iconPath + "play.svg")
        .setBackgroundColor(transparentBackground)
        .setSize(Dim{1}, Dim{1})
        .setZIndex(2)
        .setParent(&playButton);

    play_button_paused_image.setImage(iconPath + "pause.svg")
        .setBackgroundColor(transparentBackground)
        .setSize(Dim{1}, Dim{1})
        .setVisible(false)
        .setZIndex(2)
        .setParent(&playButton);

    TextButton nextButton;
    nextButton.setSize(Dim{0, 40}, Dim{0, 40})
        .setPosition(Dim{0.5f, 40}, Dim{0.4f, -20})
        .setParent(&now_playing_bar)
        .setZIndex(0)
        .setOnClick(on_next_button_pressed)
        .setBackgroundColor(transparentBackground)
        .setHoverColor(transparentBackground)
        .setPressedColor(transparentBackground);

    ImageLabel nextButtonImage;
    nextButtonImage.setSize(Dim{1.0f}, Dim{1.0f})
    .setImage(iconPath + "skip-forward.svg")
    .setBackgroundColor(transparentBackground)
    .setParent(&nextButton);

    repeatButton.setSize(Dim{0, 40}, Dim{0, 40})
        .setPosition(Dim{0.5f, 100}, Dim{0.4f, -20})
        .setParent(&now_playing_bar)
        .setZIndex(0)
        .setOnClick(on_repeatButton_pressed)
        .setBackgroundColor(transparentBackground)
        .setHoverColor(transparentBackground)
        .setPressedColor(transparentBackground);

    ImageLabel repeatButtonImage;
    repeatButtonImage.setSize(Dim{1.0f}, Dim{1.0f})
    .setImage(iconPath + "repeat.svg")
    .setBackgroundColor(transparentBackground)
    .setParent(&repeatButton);

    TextButton backButton;
    backButton.setSize(Dim{0, 40}, Dim{0, 40})
        .setPosition(Dim{0.5f, -80}, Dim{0.4f, -20})
        .setParent(&now_playing_bar)
        .setZIndex(0)
        .setOnClick(on_back_button_pressed)
        .setBackgroundColor(transparentBackground)
        .setHoverColor(transparentBackground)
        .setPressedColor(transparentBackground);

    ImageLabel backButtonImage;
    backButtonImage.setSize(Dim{1.0f}, Dim{1.0f})
    .setImage(iconPath + "skip-backward.svg")
    .setBackgroundColor(transparentBackground)
    .setParent(&backButton);

    TextButton shuffleButton;
    shuffleButton.setSize(Dim{0, 40}, Dim{0, 40})
        .setPosition(Dim{0.5f, -130}, Dim{0.4f, -20})
        .setParent(&now_playing_bar)
        .setZIndex(0)
        .setBackgroundColor(transparentBackground)
        .setHoverColor(transparentBackground)
        .setPressedColor(transparentBackground);

    ImageLabel shuffleButtonImage;
    shuffleButtonImage.setSize(Dim{1.0f}, Dim{1.0f})
    .setImage(iconPath + "shuffle.svg")
    .setBackgroundColor(transparentBackground)
    .setParent(&shuffleButton);

    // Volume slider, right of center.
    Slider volume;
    volume.setSize(Dim{0, 100}, Dim{0.8f})
        .setPosition(Dim{0.8f}, Dim{0.1f})
        .setRange(0.0f, 1.0f)
        .setOnChange(on_volume_change)
        .setValue(0.5f)
        .setParent(&now_playing_bar);

    // ---- Sidebar: library section ----------------------------------------
    TextLabel libraryLabel;
    libraryLabel.setSize(Dim{1.0f, -20}, Dim{0, 30})
        .setText("LIBRARY")
        .setFontSize(12)
        .setTextColor(desaturated)
        .setPosition(Dim{0, 10}, Dim{0})
        .setAlign("left")
        .setBackgroundColor(backgroundColor)
        .setParent(&sidebar)
        .setFontFile(fontPath + "LibraryLabel.ttf");

    TextButton homeButton;
    homeButton.setPosition(Dim{0, 10}, Dim{0, 30})
        .setParent(&sidebar);
    style_nav_button(homeButton, "Home");

    ImageLabel homeImage;
    homeImage.setParent(&homeButton);
    style_nav_icon(homeImage, iconPath + "home.svg");

    // ---- Sidebar: options section (pinned to the bottom) ------------------
    TextLabel optionsLabel;
    optionsLabel.setSize(Dim{1.0f, -20}, Dim{0, 30})
        .setText("OPTIONS")
        .setFontSize(12)
        .setTextColor(desaturated)
        .setPosition(Dim{0, 10}, Dim{1.0f, -280})
        .setAlign("left")
        .setBackgroundColor(backgroundColor)
        .setParent(&sidebar)
        .setFontFile(fontPath + "LibraryLabel.ttf");

    TextButton settingsButton;
    settingsButton.setPosition(Dim{0, 10}, Dim{1.0f, -170})
        .setParent(&sidebar);
    style_nav_button(settingsButton, "Settings");

    ImageLabel settingsImage;
    settingsImage.setParent(&settingsButton);
    style_nav_icon(settingsImage, iconPath + "settings.svg");

    TextButton themesButton;
    themesButton.setPosition(Dim{0, 10}, Dim{1.0f, -210})
        .setParent(&sidebar);
    style_nav_button(themesButton, "Themes");

    ImageLabel themesImage;
    themesImage.setParent(&themesButton);
    style_nav_icon(themesImage, iconPath + "themes.svg");

    TextButton pluginsButton;
    pluginsButton.setPosition(Dim{0, 10}, Dim{1.0f, -250})
        .setParent(&sidebar);
    style_nav_button(pluginsButton, "Plugins");

    ImageLabel pluginsImage;
    pluginsImage.setParent(&pluginsButton);
    style_nav_icon(pluginsImage, iconPath + "plugin.svg");

    // ---- Content pages ---------------------------------------------------
    // One blank page per navigation button; show_page() reveals the selected
    // one, and update_pages() keeps them sized to the available space.
    std::vector<TextButton*> sidebar_buttons = {
        &homeButton, &pluginsButton, &themesButton, &settingsButton
    };

    for (size_t i = 0; i < sidebar_buttons.size(); ++i) {
        auto page = std::make_unique<Widget>();
        page->setBackgroundColor(backgroundColor)
            .setParent(&app);

        sidebar_pages.push_back(std::move(page));
    }

    // Wire each navigation button to its page.
    homeButton.setOnClick(on_home_press);
    pluginsButton.setOnClick(on_plugins_press);
    themesButton.setOnClick(on_themes_press);
    settingsButton.setOnClick(on_settings_press);

    // ---- Home page: search bar and results -------------------------------
    search_bar.setSize(Dim{1.0f}, Dim{0, 60})
        .setFontFile(fontPath + "LibraryWidget.ttf")
        .setPlaceholder("Search...")
        .setBackgroundColor(transparentBackground)
        .setParent(sidebar_pages.at(0).get());

    search_results.setSize(Dim{1.0f}, Dim{0, 300})
    .setBackgroundColor(transparentBackground)
    .setPosition(Dim{0}, Dim{0, 70})
    .setParent(sidebar_pages.at(0).get());

    TextLabel settingsLabel;
    settingsLabel.setSize(Dim{1.0f}, Dim{0, 40})
    .setText("Settings")
    .setBackgroundColor(transparentBackground)
    .setFontSize(30)
    .setParent(sidebar_pages.at(3).get());

    TextLabel sourcesLabel;
    sourcesLabel.setSize(Dim{1.0f, -35}, Dim{0, 40})
    .setPosition(Dim{0, 35}, Dim{0, 60})
    .setText("Sources")
    .setAlign("left")
    .setBackgroundColor(transparentBackground)
    .setFontSize(30)
    .setParent(sidebar_pages.at(3).get());

    TextLabel sourcesDescriptionLabel;
    sourcesDescriptionLabel.setSize(Dim{1.0f, -35}, Dim{0, 40})
    .setPosition(Dim{0, 35}, Dim{0, 100})
    .setText("Select where your music comes from")
    .setAlign("left")
    .setBackgroundColor(transparentBackground)
    .setFontSize(20)
    .setParent(sidebar_pages.at(3).get());

    std::vector<std::unique_ptr<TextButton>> settings_buttons;

    int sources_size = sizeof(sources) / sizeof(sources[0]);
    for (int i = 0; i < sources_size; ++i) {
        auto button = std::make_unique<TextButton>();
        button->setSize(Dim{1.0f / sources_size}, Dim{0, 50})
        .setPosition(Dim{1.0f / sources_size * i}, Dim{0, 200})
        .setText(sources[i])
        .setParent(sidebar_pages.at(3).get());

        settings_buttons.push_back(std::move(button));
    }

    // ---- Initial layout and main loop ------------------------------------
    update_pages();
    show_page(0);

    app.run();

    // Make sure no background search thread outlives the application.
    join_all_search_jobs();

    // close miniaudio
    ma_engine_uninit(&engine);

    return 0;
}

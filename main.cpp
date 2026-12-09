#include <SDL3/SDL.h>
#include <curl/curl.h>
#include "dep/mesasource/mesasource/mesasource.hpp"
#include "dep/nyuGUI-cpp/nyuGUI.hpp"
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

const int MIN_SIDEBAR_W = 150;
const int MAX_SIDEBAR_W = 400;
const int MIN_SONGBAR_W = 220;
const int MAX_SONGBAR_W = 500;
const int MIN_PAGE_W    = 300;

const int SearchResult_Height = 60;

std::string fontPath = "fonts/";

HexColor pressedColor = fromHexRGB(0xFFFFFF);
HexColor hoveredColor = fromHexRGB(0x888888);
HexColor backgroundColor = fromHexRGB(0x14161a);
HexColor transparentBackground = fromHexRGBA(0x000000);
HexColor lineColor = fromHexRGB(0x3a4048);
HexColor sidebarHover = fromHexRGB(0x232a35);
HexColor desaturated = fromHexRGB(0x98a1ad);

Widget sidebar;
Widget currentSongBar;
Widget line;
Widget line2;

ImageLabel play_button_paused_image;
ImageLabel play_button_playing_image;

TextButton sidebar_resize_hitbox;
TextButton currentSongBar_resize_hitbox;

TextInput search_bar;

ScrollingFrame search_results;

int width = 0;
int height = 0;

bool playing = false;
bool searchResultsVisible = false;

int sidebarWidth = 200;
int songBarWidth = 250;

std::vector<std::unique_ptr<Widget>> sidebar_pages;

struct CachedSearchResult {
    ms::SearchResult track;
    std::string cover_path;
};

struct SearchJob {
    unsigned id = 0;
    std::string query;
    std::vector<CachedSearchResult> items;
    std::atomic<bool> done{false};
    std::thread thread;
};

std::vector<std::unique_ptr<SearchJob>> search_jobs;
std::mutex search_jobs_mutex;
unsigned latest_search_id = 0;

static size_t write_to_file(void* ptr, size_t size, size_t nmemb, void* stream) {
    auto* out = static_cast<std::ofstream*>(stream);
    std::streamsize total_bytes = static_cast<std::streamsize>(size * nmemb);
    out->write(static_cast<const char*>(ptr), total_bytes);
    return out->good() ? static_cast<size_t>(total_bytes) : 0;
}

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
        std::cerr << "HTTP request failed with status: " << http_code << "\n";
        std::filesystem::remove(output_path);
        return false;
    }

    return true;
}

void update_pages() {
    for (auto& page : sidebar_pages) {
        page->setPosition(Dim{0, sidebarWidth + 1}, Dim{0});
        page->setSize(Dim{1.0f, -(sidebarWidth + 1 + songBarWidth)}, Dim{1.0f, -120});
    }
}

void show_page(size_t index) {
    for (size_t i = 0; i < sidebar_pages.size(); ++i) {
        sidebar_pages[i]->setVisible(i == index);
    }
}

void on_home_press()     { show_page(0); }
void on_plugins_press()  { show_page(1); }
void on_themes_press()   { show_page(2); }
void on_settings_press() { show_page(3); }

SDL_Window* window = nullptr;

void on_play_button_press() {
    playing = !playing;

    play_button_playing_image.setVisible(!playing);
    play_button_paused_image.setVisible(playing);
}

std::vector<std::unique_ptr<Widget>> search_result_widgets;
std::vector<std::unique_ptr<Widget>> search_result_lines;
std::vector<std::unique_ptr<TextLabel>> search_result_labels;
std::vector<std::unique_ptr<TextLabel>> search_result_artist_labels;
std::vector<std::unique_ptr<ImageLabel>> search_result_covers;

void clear_search_results() {
    search_result_lines.clear();
    search_result_artist_labels.clear();
    search_result_labels.clear();
    search_result_covers.clear();
    search_result_widgets.clear();
    search_results.setCanvasSize(Dim{1.0f}, Dim{0, 0});
}

void populate_search_results(const std::vector<CachedSearchResult>& items) {
    clear_search_results();

    for (size_t i = 0; i < items.size(); ++i) {
        const ms::SearchResult& track = items[i].track;
        const std::string& cover_output_path = items[i].cover_path;

        std::cout << track.cover_url << "\n";

        auto track_widget = std::make_unique<Widget>();
        track_widget->setSize(Dim{1.0f}, Dim{0, SearchResult_Height})
            .setPosition(Dim{0}, Dim{0, static_cast<int>(SearchResult_Height * i)})
            .setBackgroundColor(transparentBackground)
            .setParent(&search_results);

        auto track_name = std::make_unique<TextLabel>();
        track_name->setSize(Dim{1.0f, -(SearchResult_Height + 5)}, Dim{0.5f})
            .setPosition(Dim{0, SearchResult_Height + 5}, Dim{0.5f, -SearchResult_Height / 2})
            .setText(track.title)
            .setTextColor(pressedColor)
            .setBackgroundColor(transparentBackground)
            .setFontFile(fontPath + "LibraryWidget.ttf")
            .setAlign("left")
            .setParent(track_widget.get());

        auto track_artist = std::make_unique<TextLabel>();
        track_artist->setSize(Dim{1.0f, -(SearchResult_Height + 5)}, Dim{0.5f})
            .setPosition(Dim{0, SearchResult_Height + 5}, Dim{1.0f, -SearchResult_Height / 2})
            .setText(track.artist)
            .setTextColor(pressedColor)
            .setBackgroundColor(transparentBackground)
            .setFontFile(fontPath + "LibraryWidget.ttf")
            .setAlign("left")
            .setParent(track_widget.get());

        auto track_cover = std::make_unique<ImageLabel>();
        track_cover->setSize(Dim{0, SearchResult_Height}, Dim{0, SearchResult_Height})
            .setPosition(Dim{0, 2}, Dim{0})
            .setImage("icons/DefaultAlbumColor.svg")
            .setParent(track_widget.get());

        auto line7 = std::make_unique<Widget>();
        line7->setSize(Dim{1.0f}, Dim{0, 1})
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
        search_result_lines.push_back(std::move(line7));
    }

    search_results.setCanvasSize(
        Dim{1.0f},
        Dim{0, static_cast<int>(items.size() * SearchResult_Height)}
    );
}

void start_search(const std::string& query) {
    auto job = std::make_unique<SearchJob>();
    job->query = query;

    {
        std::lock_guard<std::mutex> lock(search_jobs_mutex);
        job->id = ++latest_search_id;
    }

    SearchJob* raw = job.get();
    job->thread = std::thread([raw]() {
        try {
            std::error_code ec;
            std::filesystem::create_directories("cache/images", ec);

            std::vector<ms::SearchResult> found = ms::search(raw->query);
            raw->items.reserve(found.size());

            for (const auto& track : found) {
                std::string cover_path = "cache/images/" + track.id + ".jpg";
                bool ok = std::filesystem::exists(cover_path, ec) ||
                          download_image(track.cover_url, cover_path);
                raw->items.push_back(CachedSearchResult{
                    track,
                    ok ? cover_path : std::string{}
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
        if (job->id == current_latest) {
            populate_search_results(job->items);
        }
    }
}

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
}

void on_mouse_move(float x, float) {
    if (sidebar_resize_hitbox.pressed_) {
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

void on_key_press(SDL_KeyboardEvent e) {
    if (!e.down) return;

    if (e.key == SDLK_ESCAPE) {
        searchResultsVisible = false;
        return;
    }

    if (e.key == SDLK_RETURN && search_bar.focused_) {
        std::cout << "searching\n";
        clear_search_results();
        searchResultsVisible = true;

        std::string query = search_bar.text;
        start_search(query);
    }
}

int main() {

    std::filesystem::create_directories("cache/images");

    Root app;

    window = app.window;

    app.setBackgroundColor(backgroundColor)
    .setOnUpdate(on_update)
    .setOnMouseMove(on_mouse_move)
    .setOnKeyPress(on_key_press)
    .setTitle("Black Mesa Music");

    sidebar.setSize(Dim{0, 200}, Dim{1.0f})
    .setParent(&app)
    .setBackgroundColor(backgroundColor);

    currentSongBar.setSize(Dim{0, 250}, Dim{1.0f})
    .setParent(&app)
    .setBackgroundColor(backgroundColor)
    .setZIndex(1)
    .setPosition(Dim{1, -250}, Dim{0});

    line.setSize(Dim{0, 1}, Dim{1.0f})
    .setPosition(Dim{0, 200}, Dim{0})
    .setZIndex(0)
    .setParent(&app)
    .setBackgroundColor(lineColor);

    sidebar_resize_hitbox.setSize(Dim{0, 8},Dim{1.0f, -120})
    .setPosition(Dim{0, 196}, Dim{0})
    .setBackgroundColor(transparentBackground)
    .setHoverColor(transparentBackground)
    .setPressedColor(transparentBackground)
    .setParent(&app);

    currentSongBar_resize_hitbox.setSize(Dim{0, 8},Dim{1.0f, -120})
    .setPosition(Dim{1, -254}, Dim{0})
    .setBackgroundColor(transparentBackground)
    .setHoverColor(transparentBackground)
    .setPressedColor(transparentBackground)
    .setZIndex(10)
    .setParent(&app);

    line2.setSize(Dim{0, 1}, Dim{1.0f})
    .setPosition(Dim{0, 0}, Dim{0})
    .setParent(&currentSongBar)
    .setBackgroundColor(lineColor);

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
    homeButton.setSize(Dim{1.0f, -20}, Dim{0, 30})
    .setPosition(Dim{0, 10}, Dim{0, 30})
    .setText("Home")
    .setAlign("left")
    .setFontFile(fontPath + "LibraryWidget.ttf")
    .setBackgroundColor(backgroundColor)
    .setHoverColor(sidebarHover)
    .setPressedColor(sidebarHover)
    .setParent(&sidebar);

    ImageLabel album_cover;
    album_cover.setSize(Dim{0.9f}, Dim{0, 220})
    .setPosition(Dim{0.05f}, Dim{0, 11})
    .setImage("icons/DefaultAlbumColor.svg")
    .setScaleMode(ScaleMode::Fit)
    .setBackgroundColor(backgroundColor)
    .setParent(&currentSongBar);

    TextLabel title_big;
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

    TextButton artist_big;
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

    Widget now_playing_bar;
    now_playing_bar.setSize(Dim{1}, Dim{0, 120})
    .setPosition(Dim{0}, Dim{1.0f, -120})
    .setZIndex(2)
    .setBackgroundColor(backgroundColor)
    .setParent(&app);

    Widget line6;
    line6.setSize(Dim{1.0f}, Dim{0, 1})
    .setBackgroundColor(lineColor)
    .setParent(&now_playing_bar);

    TextButton playButton;
    playButton.setSize(Dim{0, 40}, Dim{0, 40})
    .setPosition(Dim{0.5f, -20}, Dim{0.5f, -20})
    .setOnClick(on_play_button_press)
    .setParent(&now_playing_bar)
    .setZIndex(0)
    .setBackgroundColor(transparentBackground)
    .setHoverColor(transparentBackground)
    .setPressedColor(transparentBackground);

    ImageLabel playImage;
    playImage.setSize(Dim{1.5f}, Dim{1.5f})
    .setPosition(Dim{-0.25f}, Dim{-0.25f})
    .setImage("icons/playImage.svg")
    .setBackgroundColor(transparentBackground)
    .setScaleMode(ScaleMode::Fit)
    .setZIndex(1)
    .setParent(&playButton);

    play_button_playing_image.setImage("icons/play.svg")
    .setBackgroundColor(transparentBackground)
    .setSize(Dim{1}, Dim{1})
    .setZIndex(2)
    .setParent(&playButton);

    play_button_paused_image.setImage("icons/pause.svg")
    .setBackgroundColor(transparentBackground)
    .setSize(Dim{1}, Dim{1})
    .setVisible(false)
    .setZIndex(2)
    .setParent(&playButton);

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
    settingsButton.setSize(Dim{1.0f, -20}, Dim{0, 30})
    .setPosition(Dim{0, 10}, Dim{1.0f, -170})
    .setText("Settings")
    .setAlign("left")
    .setFontFile(fontPath + "LibraryWidget.ttf")
    .setBackgroundColor(backgroundColor)
    .setHoverColor(sidebarHover)
    .setPressedColor(sidebarHover)
    .setParent(&sidebar);

    ImageLabel settingsImage;
    settingsImage.setSize(Dim{0, 50}, Dim{0.8f})
    .setPosition(Dim{0, 100}, Dim{0.1f})
    .setScaleMode("fit")
    .setBackgroundColor(transparentBackground)
    .setImage("icons/settings.svg")
    .setParent(&settingsButton);

    TextButton themesButton;
    themesButton.setSize(Dim{1.0f, -20}, Dim{0, 30})
    .setPosition(Dim{0, 10}, Dim{1.0f, -210})
    .setText("Themes")
    .setAlign("left")
    .setFontFile(fontPath + "LibraryWidget.ttf")
    .setBackgroundColor(backgroundColor)
    .setHoverColor(sidebarHover)
    .setPressedColor(sidebarHover)
    .setParent(&sidebar);

    ImageLabel themesImage;
    themesImage.setSize(Dim{0, 50}, Dim{0.8f})
    .setPosition(Dim{0, 100}, Dim{0.1f})
    .setScaleMode("fit")
    .setBackgroundColor(transparentBackground)
    .setImage("icons/themes.svg")
    .setParent(&themesButton);

    TextButton pluginsButton;
    pluginsButton.setSize(Dim{1.0f, -20}, Dim{0, 30})
    .setPosition(Dim{0, 10}, Dim{1.0f, -250})
    .setText("Plugins")
    .setAlign("left")
    .setFontFile(fontPath + "LibraryWidget.ttf")
    .setBackgroundColor(backgroundColor)
    .setHoverColor(sidebarHover)
    .setPressedColor(sidebarHover)
    .setParent(&sidebar);

    ImageLabel homeImage;
    homeImage.setSize(Dim{0, 50}, Dim{0.8f})
    .setPosition(Dim{0, 100}, Dim{0.1f})
    .setScaleMode("fit")
    .setBackgroundColor(transparentBackground)
    .setImage("icons/home.svg")
    .setParent(&homeButton);

    ImageLabel pluginsImage;
    pluginsImage.setSize(Dim{0, 50}, Dim{0.8f})
    .setPosition(Dim{0, 100}, Dim{0.1f})
    .setScaleMode("fit")
    .setBackgroundColor(transparentBackground)
    .setImage("icons/plugin.svg")
    .setParent(&pluginsButton);

    Slider volume;
    volume.setSize(Dim{0, 100}, Dim{0.8f})
    .setPosition(Dim{0.8f}, Dim{0.1f})
    .setRange(0.0f, 100.0f)
    .setValue(50.0f)
    .setParent(&now_playing_bar);

    std::vector<TextButton*> sidebar_buttons = {&homeButton, &pluginsButton, &themesButton, &settingsButton};

    for (size_t i = 0; i < sidebar_buttons.size(); ++i) {
        auto page = std::make_unique<Widget>();
        page->setBackgroundColor(backgroundColor)
        .setParent(&app);

        sidebar_pages.push_back(std::move(page));
    }

    homeButton.setOnClick(on_home_press);
    pluginsButton.setOnClick(on_plugins_press);
    themesButton.setOnClick(on_themes_press);
    settingsButton.setOnClick(on_settings_press);

    search_bar.setSize(Dim{1.0f}, Dim{0, 60})
    .setFontFile(fontPath + "LibraryWidget.ttf")
    .setPlaceholder("Search...")
    .setBackgroundColor(transparentBackground)
    .setParent(sidebar_pages.at(0).get());

    search_results.setSize(Dim{1.0f}, Dim{0, 300})
    .setBackgroundColor(transparentBackground)
    .setPosition(Dim{0}, Dim{0, 70})
    .setParent(sidebar_pages.at(0).get());

    update_pages();
    show_page(0);

    app.run();

    join_all_search_jobs();

    return 0;
}

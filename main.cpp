#include <SDL3/SDL.h>
#include "dep/mesasource/mesasource.hpp"
#include "dep/nyuGUI-cpp/nyuGUI.hpp"

ImageLabel play_button_paused_image;
ImageLabel play_button_playing_image;
bool playing = false;

void on_play_button_press() {
    playing = !playing;
    play_button_playing_image.setVisible(!playing);
    play_button_paused_image.setVisible(playing);
}

int main() {
    std::string fontPath = "fonts/";

    HexColor backgroundColor = fromHexRGB(0x14161a);
    HexColor transparentBackground = fromHexRGBA(0x000000);
    HexColor lineColor = fromHexRGB(0x3a4048);
    HexColor sidebarHover = fromHexRGB(0x232a35);
    HexColor desaturated = fromHexRGB(0x98a1ad);

    Root app;
    app.setBackgroundColor(backgroundColor)
    .setTitle("Black Mesa Music");

    Widget sidebar;
    sidebar.setSize(Dim{0, 200}, Dim{1.0f})
    .setParent(&app)
    .setBackgroundColor(backgroundColor);

    Widget currentSongBar;
    currentSongBar.setSize(Dim{0, 250}, Dim{1.0f})
    .setParent(&app)
    .setBackgroundColor(backgroundColor)
    .setZIndex(1)
    .setPosition(Dim{1, -250}, Dim{0});

    Widget line;
    line.setSize(Dim{0, 1}, Dim{1.0f})
    .setPosition(Dim{0, 200}, Dim{0})
    .setParent(&app)
    .setBackgroundColor(lineColor);

    Widget line2;
    line2.setSize(Dim{0, 1}, Dim{1.0f})
    .setPosition(Dim{1, -250}, Dim{0})
    .setParent(&currentSongBar)
    .setBackgroundColor(lineColor);

    TextLabel libraryLabel;
    libraryLabel.setSize(Dim{0.9f}, Dim{0, 30})
    .setText("LIBRARY")
    .setFontSize(12)
    .setTextColor(desaturated)
    .setPosition(Dim{0.05f}, Dim{0})
    .setAlign("left")
    .setBackgroundColor(backgroundColor)
    .setParent(&sidebar)
    .setFontFile(fontPath + "LibraryLabel.ttf");

    TextButton songs;
    songs.setSize(Dim{0.9f}, Dim{0, 30})
    .setPosition(Dim{0.05f}, Dim{0, 30})
    .setText("Songs")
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

    TextLabel artist_big;
    artist_big.setSize(Dim{0.9f}, Dim{0, 50})
    .setPosition(Dim{0.05f}, Dim{0, 280})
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

    TextLabel year_big;
    year_big.setSize(Dim{0.9f}, Dim{0, 50})
    .setPosition(Dim{0.05f}, Dim{0, 310})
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

    Widget line5;
    line5.setSize(Dim{1.0f}, Dim{0, 1})
    .setParent(&now_playing_bar)
    .setBackgroundColor(lineColor);

    TextButton playButton;
    playButton.setSize(Dim{0, 40}, Dim{0, 40})
    .setPosition(Dim{0.5f, -20}, Dim{0.5f, -20})
    .setOnClick(on_play_button_press)
    .setParent(&now_playing_bar);

    play_button_playing_image.setImage("icons/play.svg")
    .setBackgroundColor(transparentBackground)
    .setSize(Dim{1}, Dim{1})
    .setParent(&playButton);

    play_button_paused_image.setImage("icons/pause.svg")
    .setBackgroundColor(transparentBackground)
    .setSize(Dim{1}, Dim{1})
    .setVisible(false)
    .setParent(&playButton);

    TextLabel settingsLabel;
    settingsLabel.setSize(Dim{0.9f}, Dim{0, 30})
    .setText("SETTINGS")
    .setFontSize(12)
    .setTextColor(desaturated)
    .setPosition(Dim{0.05f}, Dim{1.0f, -250})
    .setAlign("left")
    .setBackgroundColor(backgroundColor)
    .setParent(&sidebar)
    .setFontFile(fontPath + "LibraryLabel.ttf");

    TextButton settingsButton;
    settingsButton.setSize(Dim{0.9f}, Dim{0, 30})
    .setPosition(Dim{0.05f}, Dim{1.0f, -220})
    .setText("Settings")
    .setAlign("left")
    .setFontFile(fontPath + "LibraryWidget.ttf")
    .setBackgroundColor(backgroundColor)
    .setHoverColor(sidebarHover)
    .setPressedColor(sidebarHover)
    .setParent(&sidebar);

    ImageLabel settingsImage;
    settingsImage.setSize(Dim{0.2f}, Dim{0.8f})
    .setPosition(Dim{0.5f}, Dim{0.1f})
    .setScaleMode("fit")
    .setBackgroundColor(transparentBackground)
    .setImage("icons/settings.svg")
    .setParent(&settingsButton);

    TextButton pluginButton;
    pluginButton.setSize(Dim{0.9f}, Dim{0, 30})
    .setPosition(Dim{0.05f}, Dim{1.0f, -180})
    .setText("Plugins")
    .setAlign("left")
    .setFontFile(fontPath + "LibraryWidget.ttf")
    .setBackgroundColor(backgroundColor)
    .setHoverColor(sidebarHover)
    .setPressedColor(sidebarHover)
    .setParent(&sidebar);

    ImageLabel songsImage;
    songsImage.setSize(Dim{0.2f}, Dim{0.8f})
    .setPosition(Dim{0.5f}, Dim{0.1f})
    .setScaleMode("fit")
    .setBackgroundColor(transparentBackground)
    .setImage("icons/songs.svg")
    .setParent(&songs);

    ImageLabel pluginsImage;
    pluginsImage.setSize(Dim{0.2f}, Dim{0.8f})
    .setPosition(Dim{0.5f}, Dim{0.1f})
    .setScaleMode("fit")
    .setBackgroundColor(transparentBackground)
    .setImage("icons/plugin.svg")
    .setParent(&pluginButton);

    Slider volume;
    volume.setSize(Dim{0, 100}, Dim{0.8f})
    .setPosition(Dim{0.8f}, Dim{0.1f})
    .setRange(0.0f, 100.0f)
    .setValue(50.0f)
    .setParent(&now_playing_bar);

    ScrollingFrame songsFrame;
    songsFrame.setSize(Dim{0, 200}, Dim{0, 200})
    .setPosition(Dim{0.5f, -100}, Dim{0.5f, -100})
    .setCanvasSize(Dim{1.0f}, Dim{2.0f})
    .setParent(&app);

    app.run();
    return 0;
}

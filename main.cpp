#include <SDL3/SDL.h>
#include "dep/mesasource/mesasource.hpp"
#include "dep/nyuGUI-cpp/nyuGUI.hpp"

int main() {

    std::string fontPath = "fonts/";

    HexColor backgroundColor = fromHexRGB(0x14161a);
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
    .setPosition(Dim{1, -230}, Dim{0});

    Widget line;
    line.setSize(Dim{0, 1}, Dim{1.0f})
    .setPosition(Dim{0, 200}, Dim{0})
    .setParent(&app)
    .setBackgroundColor(lineColor);

    Widget line2;
    line2.setSize(Dim{0, 1}, Dim{1.0f})
    .setPosition(Dim{1, -250}, Dim{0})
    .setParent(&app)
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
    album_cover.setSize(Dim{0.8f}, Dim{0.3f})
    .setPosition(Dim{0.1f}, Dim{0.5f})
    .setImage("icons/DefaultAlbumColor.svg")
    .setScaleMode(ScaleMode::Fit) //67
    .setBackgroundColor(backgroundColor)
    .setParent(&currentSongBar);

    app.run();
    return 0;
}

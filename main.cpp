#include <SDL3/SDL.h>
#include "dep/mesasource/mesasource.hpp"
#include "dep/nyuGUI-cpp/nyuGUI.hpp"

int main() {

    HexColor backgroundColor = fromHexRGB(0x121212);
    HexColor sidebarColor = fromHexRGB(0x202020);

    Root app;
    app.setBackgroundColor(backgroundColor)
    .setTitle("Black Mesa Music");

    Widget sidebar;
    sidebar.setSize(Dim{0, 120}, Dim{1.0f})
    .setParent(&app)
    .setBackgroundColor(sidebarColor);

    app.run();
    return 0;
}

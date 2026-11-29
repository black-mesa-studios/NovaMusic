#include <SDL3/SDL.h>
#include "dep/mesasource/mesasource.hpp"
#include "dep/nyuGUI-cpp/nyuGUI.hpp"

int main() {
    HexColor backgroundColor = fromHexRGB(0x121212);
    Root app;
    app.setBackgroundColor(backgroundColor)
    .setTitle("Black Mesa Music");
    app.run();
    return 0;
}

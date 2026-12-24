CXX := g++
CXXFLAGS := -std=c++23 -Wall -Wextra -Idep/nyuGUI-cpp -Idep/mesasource/mesasource -Idep/miniaudio -g
LDLIBS := -lSDL3 -lSDL3_image -lSDL3_ttf -lcurl -pthread -ldl -lm

BIN := novamusic
DESKTOP := novamusic.desktop
ICON := assets/novamusic.png
ICON_NAME := novamusic
APPDIR := AppDir

.PHONY: all build run appimage update_dep clean_dep clean

all: build

build: $(BIN)

$(BIN): main.cpp
	$(CXX) $(CXXFLAGS) main.cpp $(LDLIBS) -o $@

run: build
	./$(BIN)

# Build a self-contained AppImage. Fonts and icons are placed in
# usr/share/novamusic, which main.cpp discovers relative to the executable.
# NO_STRIP works around linuxdeploy's old bundled strip, which cannot read the
# .relr.dyn ELF section used by libraries on modern distributions.
appimage: build
	rm -rf $(APPDIR)
	mkdir -p $(APPDIR)/usr/share/novamusic
	cp -R fonts icons $(APPDIR)/usr/share/novamusic/
	NO_STRIP=1 linuxdeploy --appdir $(APPDIR) \
		--executable $(BIN) \
		--desktop-file $(DESKTOP) \
		--icon-file $(ICON) \
		--icon-filename $(ICON_NAME) \
		--output appimage

clean_dep:
	rm -rf dep/*

update_dep:
	@mkdir -p dep
	@mkdir -p dep/miniaudio
	@if [ -d dep/nyuGUI-cpp/.git ]; then \
		git -C dep/nyuGUI-cpp pull --ff-only; \
	else \
		git clone https://github.com/Wjanek13/nyuGUI-cpp.git dep/nyuGUI-cpp; \
	fi
	@if [ -d dep/mesasource/.git ]; then \
		git -C dep/mesasource pull --ff-only; \
	else \
		git clone https://github.com/black-mesa-studios/mesasource.git dep/mesasource; \
	fi
	@if [ ! -f dep/miniaudio/miniaudio.h ]; then \
		wget https://raw.githubusercontent.com/mackron/miniaudio/master/miniaudio.h -P ./dep/miniaudio/; \
	fi

clean:
	rm -rf $(BIN) $(APPDIR) *.AppImage
clean_cache:
	rm -rf cache/tracks/* cache/images/*

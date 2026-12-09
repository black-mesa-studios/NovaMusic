CXX := g++
CXXFLAGS := -std=c++17 -Wall -Wextra -Idep/nyuGUI-cpp -Idep/mesasource -lSDL3 -lSDL3_image -lSDL3_ttf -lcurl

.PHONY: all build update_dep clean

all: build

build:
	$(CXX) $(CXXFLAGS) main.cpp -o main
run:
	./main
clean_dep:
	rm -rf dep/*
update_dep:
	@mkdir -p dep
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

clean:
	rm -f main

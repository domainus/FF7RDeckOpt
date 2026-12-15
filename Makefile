MINGW_CXX ?= x86_64-w64-mingw32-g++
CXXFLAGS := -O3 -std=c++20 -shared -static -static-libgcc -static-libstdc++ -Isrc -DWIN32_LEAN_AND_MEAN -DNOMINMAX
LDFLAGS := -luser32 -lkernel32 -luuid -Wl,--enable-stdcall-fixup

OUT := build/d3d12.dll
SRCS := src/d3d12_opt.cpp src/d3d12.def

.PHONY: all clean

all: $(OUT)

$(OUT): $(SRCS)
	@mkdir -p build
	$(MINGW_CXX) $(CXXFLAGS) $(SRCS) -o $(OUT) $(LDFLAGS)

clean:
	rm -rf build

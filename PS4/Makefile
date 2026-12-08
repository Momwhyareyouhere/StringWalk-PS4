# StringWalk PS4 (OpenOrbis) build.
#   make            -> eboot.bin + IV0000-SWLK00001_00-STRINGWALK0000.pkg
#   make host       -> desktop test binary (build/stringwalk-host)
#   make clean

TITLE       := StringWalk PS4
VERSION     := 1.10
TITLE_ID    := SWLK00001
CONTENT_ID  := IV0000-SWLK00001_00-STRINGWALK000000

OO_PS4_TOOLCHAIN ?= $(HOME)/OpenOrbis/PS4Toolchain
TOOLCHAIN   := $(OO_PS4_TOOLCHAIN)
export OO_PS4_TOOLCHAIN
# OpenOrbis PkgTool.Core is .NET Core 3.0 and needs OpenSSL 1.1 on modern Arch.
SSL11_LIBS  ?= $(HOME)/OpenOrbis/ssl11
DOTNET_ENV  := env DOTNET_SYSTEM_GLOBALIZATION_INVARIANT=1 LD_LIBRARY_PATH=$(SSL11_LIBS)
PROJDIR     := src
INTDIR      := build/ps4
UNAME_S     := $(shell uname -s)

ifeq ($(UNAME_S),Linux)
	CC := clang
	CXX := clang++
	LD := ld.lld
	CDIR := linux
else
	CC := /usr/local/opt/llvm/bin/clang
	CXX := /usr/local/opt/llvm/bin/clang++
	LD := /usr/local/opt/llvm/bin/ld.lld
	CDIR := macos
endif

LIBS := -lc -lkernel -lc++ -lSceUserService -lSceVideoOut -lSceAudioOut -lScePad \
        -lSceSysmodule -lSceFreeType -lSceNet -lSceNetCtl -lSceImeDialog -lSceCommonDialog \
        -lSceSystemService -lpthread -lSDL2 -lSDL2main

CFLAGS   := --target=x86_64-pc-freebsd12-elf -fPIC -funwind-tables -c -DSW_PS4 \
            -D_POSIX_C_SOURCE=200809L -O2 -std=c++17 -isysroot $(TOOLCHAIN) \
            -isystem $(TOOLCHAIN)/include
CXXFLAGS := $(CFLAGS) -isystem $(TOOLCHAIN)/include/c++/v1 -include time.h
LDFLAGS  := -m elf_x86_64 -pie --script $(TOOLCHAIN)/link.x --eh-frame-hdr \
            -L$(TOOLCHAIN)/lib $(LIBS) $(TOOLCHAIN)/lib/crt1.o

CPPFILES := $(wildcard $(PROJDIR)/*.cpp)
OBJS     := $(patsubst $(PROJDIR)/%.cpp,$(INTDIR)/%.o,$(CPPFILES))
ASSETS   := $(shell find assets -type f 2>/dev/null)
LIBMODULES := $(wildcard sce_module/*)

.PHONY: all pkg host clean
all: $(CONTENT_ID).pkg

$(CONTENT_ID).pkg: pkg.gp4
	$(DOTNET_ENV) $(TOOLCHAIN)/bin/$(CDIR)/PkgTool.Core pkg_build $< .

pkg.gp4: eboot.bin sce_sys/about/right.sprx sce_sys/param.sfo sce_sys/icon0.png sce_sys/pic1.png $(LIBMODULES) $(ASSETS)
	$(TOOLCHAIN)/bin/$(CDIR)/create-gp4 -out $@ --content-id=$(CONTENT_ID) --files "$^"
	python3 tools/fix_gp4.py $@

sce_sys/param.sfo: Makefile
	$(DOTNET_ENV) $(TOOLCHAIN)/bin/$(CDIR)/PkgTool.Core sfo_new $@
	$(DOTNET_ENV) $(TOOLCHAIN)/bin/$(CDIR)/PkgTool.Core sfo_setentry $@ APP_TYPE --type Integer --maxsize 4 --value 1
	$(DOTNET_ENV) $(TOOLCHAIN)/bin/$(CDIR)/PkgTool.Core sfo_setentry $@ APP_VER --type Utf8 --maxsize 8 --value '$(VERSION)'
	$(DOTNET_ENV) $(TOOLCHAIN)/bin/$(CDIR)/PkgTool.Core sfo_setentry $@ ATTRIBUTE --type Integer --maxsize 4 --value 0
	$(DOTNET_ENV) $(TOOLCHAIN)/bin/$(CDIR)/PkgTool.Core sfo_setentry $@ CATEGORY --type Utf8 --maxsize 4 --value 'gd'
	$(DOTNET_ENV) $(TOOLCHAIN)/bin/$(CDIR)/PkgTool.Core sfo_setentry $@ CONTENT_ID --type Utf8 --maxsize 48 --value '$(CONTENT_ID)'
	$(DOTNET_ENV) $(TOOLCHAIN)/bin/$(CDIR)/PkgTool.Core sfo_setentry $@ DOWNLOAD_DATA_SIZE --type Integer --maxsize 4 --value 0
	$(DOTNET_ENV) $(TOOLCHAIN)/bin/$(CDIR)/PkgTool.Core sfo_setentry $@ SYSTEM_VER --type Integer --maxsize 4 --value 0
	$(DOTNET_ENV) $(TOOLCHAIN)/bin/$(CDIR)/PkgTool.Core sfo_setentry $@ TITLE --type Utf8 --maxsize 128 --value '$(TITLE)'
	$(DOTNET_ENV) $(TOOLCHAIN)/bin/$(CDIR)/PkgTool.Core sfo_setentry $@ TITLE_ID --type Utf8 --maxsize 12 --value '$(TITLE_ID)'
	$(DOTNET_ENV) $(TOOLCHAIN)/bin/$(CDIR)/PkgTool.Core sfo_setentry $@ VERSION --type Utf8 --maxsize 8 --value '$(VERSION)'

eboot.bin: $(INTDIR) $(OBJS)
	$(LD) $(INTDIR)/*.o -o $(INTDIR)/stringwalk.elf $(LDFLAGS)
	$(TOOLCHAIN)/bin/$(CDIR)/create-fself -in=$(INTDIR)/stringwalk.elf -out=$(INTDIR)/stringwalk.oelf --eboot "eboot.bin" --paid 0x3800000000000011

$(INTDIR):
	mkdir -p $(INTDIR)

$(INTDIR)/%.o: $(PROJDIR)/%.cpp
	$(CXX) $(CXXFLAGS) -o $@ $<

# Desktop build for fast iteration/tests.
HOST_CXXFLAGS := -std=c++17 -O1 -g -DSW_HOST -I$(PROJDIR) $(shell pkg-config --cflags sdl2 freetype2)
HOST_LDLIBS  := $(shell pkg-config --libs sdl2 freetype2) -lpthread
HOST_OBJS    := $(patsubst $(PROJDIR)/%.cpp,build/host/%.o,$(CPPFILES))

host: build/host/stringwalk

build/host/stringwalk: $(HOST_OBJS)
	$(CXX) $^ -o $@ $(HOST_LDLIBS)

build/host/%.o: $(PROJDIR)/%.cpp
	mkdir -p $(dir $@)
	$(CXX) $(HOST_CXXFLAGS) -c -o $@ $<

clean:
	rm -rf $(INTDIR) build/host build/stringwalk-host eboot.bin pkg.gp4 sce_sys/param.sfo $(CONTENT_ID).pkg

CXX      := g++
UNAME_M  := $(shell uname -m)

# Prefer -std=c++26 on GCC 14+ (Raspberry Pi OS Trixie / Pi 4B), falling back
# cleanly to -std=c++23 on GCC 13 dev hosts.
STD_FLAG := $(shell echo 'int main(){return 0;}' | $(CXX) -x c++ -std=c++26 -fsyntax-only - 2>/dev/null && echo -std=c++26 || echo -std=c++23)

ifeq ($(UNAME_M),aarch64)
  ARCH_FLAGS := -mcpu=cortex-a72 -mtune=cortex-a72
  RAYLIB_DIR := $(CURDIR)/third_party/raylib/src
  USE_RAYLIB := $(shell test -f "$(RAYLIB_DIR)/raylib.h" && echo 1 || echo 0)
else
  ARCH_FLAGS := -march=native
  USE_RAYLIB := 0
endif

CXXFLAGS := $(STD_FLAG) -O3 $(ARCH_FLAGS) -fopenmp \
            -Wall -Wextra -Wshadow -Wnull-dereference -Wformat=2 \
            -I/usr/include/libdrm -I/usr/include/apriltag

LDFLAGS  := -lGLESv2 -lEGL -ldrm -lgbm -lapriltag -lpng -lpthread -ldl -lm -fopenmp

ifeq ($(USE_RAYLIB),1)
  CXXFLAGS += -DLIGHTMAP_USE_RAYLIB_DRM -isystem $(RAYLIB_DIR)
  LDFLAGS  := $(RAYLIB_DIR)/libraylib.a $(LDFLAGS)
  RAYLIB_DEP := $(RAYLIB_DIR)/libraylib.a
else
  RAYLIB_DEP :=
endif

TARGET := lightmap_vis
DEPS   := src/main.cpp src/cpp26.hpp src/png_io.hpp src/scene_map.hpp \
          src/verlet.hpp src/rig_ik.hpp src/renderer_gl.hpp \
          src/camera_v4l2.hpp src/scanner.hpp src/theme.hpp src/director.hpp \
          src/world_sim.hpp src/themes/christmas/christmas_theme.hpp \
          shaders/puppet_quad.vert shaders/puppet_quad.frag \
          shaders/ribbon_rope.vert shaders/ribbon_rope.frag \
          shaders/particle.vert shaders/particle.frag \
          shaders/blackout.vert shaders/blackout.frag \
          shaders/pattern_gen.frag \
          assets/atlas_elves.png assets/atlas_gnomes.png \
          assets/atlas_wildlife.png assets/atlas_icons.png assets/atlas_props.png

$(TARGET): $(RAYLIB_DEP) $(DEPS)
	$(CXX) $(CXXFLAGS) src/main.cpp -o $(TARGET) $(LDFLAGS)

$(RAYLIB_DIR)/libraylib.a:
	@if git -C third_party/raylib apply --check ../../patches/raylib-drm-gles3.patch 2>/dev/null; then \
		git -C third_party/raylib apply ../../patches/raylib-drm-gles3.patch; \
	fi
	$(MAKE) -C $(RAYLIB_DIR) PLATFORM=PLATFORM_DRM GRAPHICS=GRAPHICS_API_OPENGL_ES3 -j4

atlases:
	/usr/bin/python3 ../tools/gen_atlases.py

clean:
	rm -f $(TARGET)

.PHONY: clean atlases

# Makefile for V4L2 Single Video Demo

# Compiler settings
CROSS_COMPILE = aarch64-poky-linux-
CXX = $(CROSS_COMPILE)g++

# Compiler flags
CXXFLAGS = -mcpu=cortex-a55+crypto -mbranch-protection=standard -fstack-protector-strong -O2 -D_FORTIFY_SOURCE=2 -Wformat -Wformat-security -Werror=format-security --sysroot=/opt/poky/5.0.6/sysroots/cortexa55-poky-linux -std=c++17 -g -Wall -Wextra -fPIC

# Include directories
INCLUDES = -I/opt/poky/5.0.6/sysroots/cortexa55-poky-linux/usr/include/wayland \
           -I/opt/poky/5.0.6/sysroots/cortexa55-poky-linux/usr/include/libdrm \
           -I/opt/poky/5.0.6/sysroots/cortexa55-poky-linux/usr/include/opencv4 \
		   -I./common/inc \
		   -I./

# Library paths
LDFLAGS = --sysroot=/opt/poky/5.0.6/sysroots/cortexa55-poky-linux
LIBS = -lpthread

# Source files
CPP_SOURCES := $(wildcard common/src/*.cpp)
SOURCES := main.cpp $(CPP_SOURCES)

# Object files
OBJECTS = $(SOURCES:.cpp=.o)

# Executable name
TARGET = v4l2_single_capture

.PHONY: all clean

all: $(TARGET)

$(TARGET): $(OBJECTS)
	$(CXX) $(LDFLAGS) $(OBJECTS) -o $@ $(LIBS)

# Compile C++ source files
%.o: %.cpp
	$(CXX) $(CXXFLAGS) $(INCLUDES) -c $< -o $@

clean:
	rm -f $(OBJECTS) $(TARGET)

# Dependencies
main.o: main.cpp 
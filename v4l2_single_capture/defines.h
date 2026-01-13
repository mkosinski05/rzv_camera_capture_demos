
#ifndef DEFINES_H
#define DEFINES_H

// Media device paths
#define MEDIA_DEVICE "/dev/media0"
#define TC358743_SUBDEV "/dev/v4l-subdev1"
#define VIDEO_DEVICE "/dev/video0"
#define EDID_FILE "1080p60.bin"

// Frame parameters
#define WIDTH 1920
#define HEIGHT 1080
#define PIXEL_FORMAT V4L2_PIX_FMT_UYVY
#define NUM_BUFFERS 4
#define FRAME_COUNT 5

#endif
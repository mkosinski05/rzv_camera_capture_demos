/**
 * TC358743 V4L2 Capture with Wayland Weston Display
 * For Renesas RZ/V2N MPU
 * 
 * This program captures video from TC358743 via CSI-2,
 * sets up a media pipeline, and displays to Wayland Weston compositor.
 */

#include <stdio.h>
#include <stdlib.h>
#include <cstdint>
#include <cstring>
#include <unistd.h>
#include <fcntl.h>
#include <cerrno>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <poll.h>
#include <linux/videodev2.h>
#include <linux/media.h>

#include "defines.h"
#include "v4l2.h"

// Buffer structure for MMAP
struct buffer {
    void *start;
    size_t length;
};

static struct buffer *buffers = nullptr;
static unsigned int n_buffers = 0;
static int fd_video = -1;


/**
 * Initialize V4L2 video capture device
 */
int init_video_device(const char *dev_name) {
    struct v4l2_capability cap;
    struct v4l2_format fmt;
    
    printf("Opening video device: %s\n", dev_name);
    fd_video = open(dev_name, O_RDWR | O_NONBLOCK, 0);
    if (fd_video < 0) {
        perror("Cannot open video device");
        return -1;
    }
    
    // Step 1: Query device capabilities
    if (ioctl(fd_video, VIDIOC_QUERYCAP, &cap) == -1) {
        perror("VIDIOC_QUERYCAP failed");
        close(fd_video);
        fd_video = -1;
        return -1;
    }
    
    printf("Driver: %s, Card: %s, Bus: %s\n",
           cap.driver, cap.card, cap.bus_info);
    
    if (!(cap.capabilities & V4L2_CAP_VIDEO_CAPTURE)) {
        fprintf(stderr, "Device does not support video capture\n");
        close(fd_video);
        fd_video = -1;
        return -1;
    }
    
    if (!(cap.capabilities & V4L2_CAP_STREAMING)) {
        fprintf(stderr, "Device does not support streaming\n");
        close(fd_video);
        fd_video = -1;
        return -1;
    }
    
    // Step 2: Set video format (UYVY 1920x1080)
    memset(&fmt, 0, sizeof(fmt));
    fmt.type = V4L2_BUF_TYPE_VIDEO_CAPTURE;
    fmt.fmt.pix.width = WIDTH;
    fmt.fmt.pix.height = HEIGHT;
    fmt.fmt.pix.pixelformat = PIXEL_FORMAT;
    fmt.fmt.pix.field = V4L2_FIELD_NONE;
    fmt.fmt.pix.colorspace = V4L2_COLORSPACE_REC709;
    
    if (ioctl(fd_video, VIDIOC_S_FMT, &fmt) == -1) {
        perror("VIDIOC_S_FMT failed");
        close(fd_video);
        fd_video = -1;
        return -1;
    }
    
    printf("Video format set: %dx%d, pixelformat: 0x%08X\n",
           fmt.fmt.pix.width, fmt.fmt.pix.height, fmt.fmt.pix.pixelformat);
    
    return 0;
}

/**
 * Initialize memory-mapped buffers for zero-copy capture
 */
int init_mmap(void) {
    struct v4l2_requestbuffers req;
    
    // Step 1: Request buffers from driver
    memset(&req, 0, sizeof(req));
    req.count = NUM_BUFFERS;
    req.type = V4L2_BUF_TYPE_VIDEO_CAPTURE;
    req.memory = V4L2_MEMORY_MMAP;
    
    if (ioctl(fd_video, VIDIOC_REQBUFS, &req) == -1) {
        perror("VIDIOC_REQBUFS failed");
        return -1;
    }
    
    if (req.count < 2) {
        fprintf(stderr, "Insufficient buffer memory\n");
        return -1;
    }
    
    buffers = static_cast<struct buffer*>(calloc(req.count, sizeof(*buffers)));
    if (!buffers) {
        perror("Cannot allocate buffer array");
        return -1;
    }
    
    // Step 2: Map each buffer to userspace
    for (n_buffers = 0; n_buffers < req.count; ++n_buffers) {
        struct v4l2_buffer buf;
        
        memset(&buf, 0, sizeof(buf));
        buf.type = V4L2_BUF_TYPE_VIDEO_CAPTURE;
        buf.memory = V4L2_MEMORY_MMAP;
        buf.index = n_buffers;
        
        if (ioctl(fd_video, VIDIOC_QUERYBUF, &buf) == -1) {
            perror("VIDIOC_QUERYBUF failed");
            return -1;
        }
        
        buffers[n_buffers].length = buf.length;
        buffers[n_buffers].start = mmap(nullptr, buf.length,
                                        PROT_READ | PROT_WRITE,
                                        MAP_SHARED, fd_video, buf.m.offset);
        
        if (buffers[n_buffers].start == MAP_FAILED) {
            perror("mmap failed");
            return -1;
        }
        
        printf("Buffer %d mapped at %p, length: %zu\n",
               n_buffers, buffers[n_buffers].start, buffers[n_buffers].length);
    }
    
    return 0;
}
#if 0
/**
 * Configure TC358743 subdevice (HDMI to CSI-2 bridge)
 */
int configure_tc358743(void) {
    int fd_subdev = -1;
    struct v4l2_dv_timings timings;
    struct v4l2_edid edid;
    FILE *edid_file = nullptr;
    uint8_t edid_data[512];
    size_t edid_size;
    
    printf("Configuring TC358743 subdevice\n");
    
    // Step 1: Open subdevice
    fd_subdev = open(TC358743_SUBDEV, O_RDWR);
    if (fd_subdev < 0) {
        perror("Cannot open TC358743 subdevice");
        return -1;
    }
    
    // Step 2: Load EDID (Extended Display Identification Data)
    edid_file = fopen(EDID_FILE, "rb");
    if (!edid_file) {
        perror("Cannot open EDID file");
        close(fd_subdev);
        return -1;
    }
    
    edid_size = fread(edid_data, 1, sizeof(edid_data), edid_file);
    fclose(edid_file);
    
    if (edid_size < 128) { // EDID minimum size
        fprintf(stderr, "EDID file too small\n");
        close(fd_subdev);
        return -1;
    }
    
    // Step 3: Set EDID to subdevice
    memset(&edid, 0, sizeof(edid));
    edid.pad = 0;
    edid.start_block = 0;
    edid.blocks = static_cast<__u32>(edid_size / 128);
    edid.edid = edid_data;
    
    if (ioctl(fd_subdev, VIDIOC_S_EDID, &edid) == -1) {
        perror("VIDIOC_S_EDID failed");
        close(fd_subdev);
        return -1;
    }
    
    printf("EDID loaded: %u blocks\n", edid.blocks);
    
    /*
    	Index: 12
	Active width: 1920
	Active height: 1080
	Total width: 2200
	Total height: 1125
	Frame format: progressive
	Polarities: +vsync +hsync
	Pixelclock: 148500000 Hz (60.00 frames per second)
	Horizontal frontporch: 88
	Horizontal sync: 44
	Horizontal backporch: 148
	Vertical frontporch: 4
	Vertical sync: 5
	Vertical backporch: 36
*/
    // Step 4: Set DV BT timings for 1080p60
    memset(&timings, 0, sizeof(timings));
    timings.type = V4L2_DV_BT_656_1120;
    timings.bt.width = 1920;
    timings.bt.height = 1080;
    timings.bt.interlaced = 0;
    timings.bt.pixelclock = 148500000; // 148.5 MHz for 1080p60
    timings.bt.hfrontporch = 88;
    timings.bt.hsync = 44;
    timings.bt.hbackporch = 148;
    timings.bt.vfrontporch = 4;
    timings.bt.vsync = 5;
    timings.bt.vbackporch = 36;
    timings.bt.standards = V4L2_DV_BT_STD_CEA861;
    timings.bt.flags = V4L2_DV_FL_REDUCED_BLANKING;
    
    if (ioctl(fd_subdev, VIDIOC_S_DV_TIMINGS, &timings) == -1) {
        perror("VIDIOC_S_DV_TIMINGS failed");
        close(fd_subdev);
        return -1;
    }
    
    printf("DV BT timings set: 1920x1080p60\n");
    
    close(fd_subdev);
    return 0;
}
#endif
/**
 * Configure media controller pipeline
 */
int configure_media_pipeline(void) {
    int ret;
    char cmd[512];
    
    printf("Configuring media pipeline\n");
    
    // Step 1: Clean setup - reset media controller
    printf("Resetting media controller...\n");
    ret = system("media-ctl -d /dev/media0 -r");
    if (ret != 0) {
        printf("Warning: media-ctl reset returned %d\n", ret);
    }
    sleep(2);
    
    // Step 2: Setup pipeline links
    printf("Setting up pipeline links...\n");
    
    // Link TC358743 to CSI-2
    snprintf(cmd, sizeof(cmd), 
             "media-ctl -d %s -l '\"tc358743 0-000f\":0 -> \"csi-16000400.csi20\":0 [1]'",
             MEDIA_DEVICE);
    ret = system(cmd);
    if (ret != 0) {
        fprintf(stderr, "Failed to set link TC358743 -> CSI\n");
        return -1;
    }
    
    // Link CRU to output
    snprintf(cmd, sizeof(cmd),
             "media-ctl -d %s -l '\"cru-ip-16000000.cru0\":1 -> \"CRU output\":0 [1]'",
             MEDIA_DEVICE);
    ret = system(cmd);
    if (ret != 0) {
        fprintf(stderr, "Failed to set link CRU -> output\n");
        return -1;
    }
    
    sleep(1);
    
    // Step 3: Set formats on all entities
    printf("Setting pipeline formats...\n");
    
    // TC358743 format
    snprintf(cmd, sizeof(cmd),
             "media-ctl -d %s -V '\"tc358743 0-000f\":0 [fmt:UYVY8_1X16/1920x1080 field:none colorspace:rec709]'",
             MEDIA_DEVICE);
    ret = system(cmd);
    if (ret != 0) {
        fprintf(stderr, "Failed to set TC358743 format\n");
        return -1;
    }
    
    // CSI input format
    snprintf(cmd, sizeof(cmd),
             "media-ctl -d %s -V '\"csi-16000400.csi20\":0 [fmt:UYVY8_1X16/1920x1080 field:none]'",
             MEDIA_DEVICE);
    ret = system(cmd);
    if (ret != 0) {
        fprintf(stderr, "Failed to set CSI input format\n");
        return -1;
    }
    
    // CSI output format
    snprintf(cmd, sizeof(cmd),
             "media-ctl -d %s -V '\"csi-16000400.csi20\":1 [fmt:UYVY8_1X16/1920x1080 field:none]'",
             MEDIA_DEVICE);
    ret = system(cmd);
    if (ret != 0) {
        fprintf(stderr, "Failed to set CSI output format\n");
        return -1;
    }
    
    sleep(1);
    
    printf("Media pipeline configured successfully\n");
    return 0;
}

/**
 * Start video capture stream
 */
int start_capturing(void) {
    unsigned int i;
    enum v4l2_buf_type type;
    
    // Step 1: Queue all buffers
    for (i = 0; i < n_buffers; ++i) {
        struct v4l2_buffer buf;
        
        memset(&buf, 0, sizeof(buf));
        buf.type = V4L2_BUF_TYPE_VIDEO_CAPTURE;
        buf.memory = V4L2_MEMORY_MMAP;
        buf.index = i;
        
        if (ioctl(fd_video, VIDIOC_QBUF, &buf) == -1) {
            perror("VIDIOC_QBUF failed");
            return -1;
        }
    }
    
    // Step 2: Start streaming
    type = V4L2_BUF_TYPE_VIDEO_CAPTURE;
    if (ioctl(fd_video, VIDIOC_STREAMON, &type) == -1) {
        perror("VIDIOC_STREAMON failed");
        return -1;
    }
    
    printf("Video capture started with %u buffers\n", n_buffers);
    return 0;
}

/**
 * Capture a single frame using V4L2 with poll()
 */
int capture_frame(void *buffer, size_t buffer_size) {
    struct v4l2_buffer buf;
    struct pollfd pfd;
    int ret;
    
    // Step 1: Wait for frame with poll()
    pfd.fd = fd_video;
    pfd.events = POLLIN;
    
    ret = poll(&pfd, 1, 2000); // 2 second timeout
    if (ret == -1) {
        perror("poll failed");
        return -1;
    }
    
    if (ret == 0) {
        fprintf(stderr, "Capture timeout\n");
        return -1;
    }
    
    // Step 2: Dequeue buffer
    memset(&buf, 0, sizeof(buf));
    buf.type = V4L2_BUF_TYPE_VIDEO_CAPTURE;
    buf.memory = V4L2_MEMORY_MMAP;
    
    if (ioctl(fd_video, VIDIOC_DQBUF, &buf) == -1) {
        perror("VIDIOC_DQBUF failed");
        return -1;
    }
    
    // Step 3: Copy frame data
    size_t bytes_to_copy = buf.bytesused;
    if (bytes_to_copy > buffer_size) {
        fprintf(stderr, "Warning: buffer overflow: %u > %zu\n", 
                buf.bytesused, buffer_size);
        bytes_to_copy = buffer_size;
    }
    
    memcpy(buffer, buffers[buf.index].start, bytes_to_copy);
    
    // Step 4: Requeue buffer for next frame
    if (ioctl(fd_video, VIDIOC_QBUF, &buf) == -1) {
        perror("VIDIOC_QBUF failed");
        return -1;
    }
    
    return static_cast<int>(bytes_to_copy);
}


/**
 * Cleanup resources
 */
void cleanup(void) {
    printf("Cleaning up resources...\n");
    
    // Stop video streamingcapture_frame
    if (fd_video >= 0) {
        enum v4l2_buf_type type = V4L2_BUF_TYPE_VIDEO_CAPTURE;
        ioctl(fd_video, VIDIOC_STREAMOFF, &type);
    }
    
    // Unmap buffers
    if (buffers) {
        for (unsigned int i = 0; i < n_buffers; ++i) {
            if (buffers[i].start != MAP_FAILED) {
                munmap(buffers[i].start, buffers[i].length);
            }
        }
        free(buffers);
        buffers = nullptr;
        n_buffers = 0;
    }
    
    // Close video device
    if (fd_video >= 0) {
        close(fd_video);
        fd_video = -1;
    }
    
}

/**
 * Main application function
 */
int main(int argc, char **argv) {
    FILE *output_file = nullptr;
    uint8_t *frame_buffer = nullptr;
    size_t frame_size;
    int frame_count = 0;

    (void)argc;
    (void)argv;
    
    printf("=== TC358743 V4L2 Event Trigger ===\n");
    
    // Step 1: Clean setup
    printf("1. Clean setup...\n");
    
    // Step 2: Configure media pipeline
    printf("2. Setting up complete pipeline...\n");
    if (configure_media_pipeline() < 0) {
        fprintf(stderr, "Failed to configure media pipeline\n");
        return EXIT_FAILURE;
    }
    
    // Step 3: Configure TC358743
    printf("3. Configuring TC358743...\n");
    if (configure_tc358743() < 0) {
        fprintf(stderr, "Failed to configure TC358743\n");
        cleanup();
        return EXIT_FAILURE;
    }
    
    // Step 4: Initialize video device
    printf("4. Initializing video device...\n");
    if (init_video_device(VIDEO_DEVICE) < 0) {
        fprintf(stderr, "Failed to initialize video device\n");
        cleanup();
        return EXIT_FAILURE;
    }
    
    // Step 5: Initialize memory mapping
    printf("5. Initializing MMAP buffers...\n");
    if (init_mmap() < 0) {
        fprintf(stderr, "Failed to initialize MMAP\n");
        cleanup();
        return EXIT_FAILURE;
    }
    
    // Step 6: Start capture
    printf("6. Starting capture...\n");
    if (start_capturing() < 0) {
        fprintf(stderr, "Failed to start capturing\n");
        cleanup();
        return EXIT_FAILURE;
    }
    
    // Allocate frame buffers
    frame_size = WIDTH * HEIGHT * 2; // UYVY is 2 bytes per pixel
    frame_buffer = static_cast<uint8_t*>(malloc(frame_size));
    
    if (!frame_buffer ) {
        perror("Cannot allocate frame buffers");
        cleanup();
        return EXIT_FAILURE;
    }
    
    // Open output file (optional)
    output_file = fopen("/tmp/test_event.raw", "wb");
    if (!output_file) {
        printf("Warning: Cannot open output file, continuing without saving\n");
    }
    
    // Step 8: Capture and display frames
    printf("8. Capturing and displaying %d frames...\n", FRAME_COUNT);
    
    while (frame_count < FRAME_COUNT) {
        int bytes_captured;
        
        printf("Waiting for frame %d...\n", frame_count + 1);
        
        // Capture frame
        bytes_captured = capture_frame(frame_buffer, frame_size);
        if (bytes_captured < 0) {
            fprintf(stderr, "Failed to capture frame %d\n", frame_count);
            break;
        }
        
        printf("Frame %d captured: %d bytes\n", frame_count + 1, bytes_captured);
        
        // Save to file (optional)
        if (output_file) {
            size_t written = fwrite(frame_buffer, 1, bytes_captured, output_file);
            if (written != static_cast<size_t>(bytes_captured)) {
                perror("Failed to write frame to file");
            }
            fflush(output_file);
        }
                
        frame_count++;
    }
    if ( frame_count > 0 )
        printf("Captured %d frames successfully\n", frame_count);
    
    // Cleanup
    if (output_file) {
        fclose(output_file);
    }
    
    if (frame_buffer) {
        free(frame_buffer);
    }
    
    cleanup();

    if ( frame_count > 0 ) 
    {
        printf("Demo completed successfully\n");
        printf("To view capture use command :\n");
        printf("gst-launch-1.0 filesrc location=/tmp/test_event.raw !   videoparse format=uyvy width=1920 height=1080 framerate=1/1 !   videoconvert ! waylandsink\n");
    }
    else
         printf("Demo Failed\n");

    

    return EXIT_SUCCESS;
}
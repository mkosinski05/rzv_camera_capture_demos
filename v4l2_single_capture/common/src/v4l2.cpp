#include <stdio.h>
#include <cstdint>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <fcntl.h>
#include <sys/ioctl.h>
#include <linux/videodev2.h>
#include <errno.h>

#define TC358743_SUBDEV "/dev/v4l-subdev1"
#define EDID_FILE "1080p60.bin"

// Function to fix EDID checksums
static void fix_edid_checksums(uint8_t *edid_data, size_t edid_size) {
    size_t block;
    
    // EDID is organized in 128-byte blocks
    for (block = 0; block < edid_size; block += 128) {
        int sum = 0;
        int i;
        
        // Calculate checksum for this block (bytes 0-126)
        for (i = 0; i < 127; i++) {
            sum += edid_data[block + i];
        }
        
        // The checksum byte (byte 127) should make the sum of all 128 bytes equal 0
        edid_data[block + 127] = (0x100 - (sum & 0xFF)) & 0xFF;
    }
}

// Alternative: Use dynamic allocation for EDID
int configure_tc358743(void) {
    int fd_subdev = -1;
    struct v4l2_dv_timings timings;
    struct v4l2_edid edid;
    FILE *edid_file = NULL;
    uint8_t *edid_data = NULL;
    size_t edid_size;
    int ret;
    
    printf("Configuring TC358743 subdevice\n");
    
    // Step 1: Open subdevice
    fd_subdev = open(TC358743_SUBDEV, O_RDWR);
    if (fd_subdev < 0) {
        perror("Cannot open TC358743 subdevice");
        return -1;
    }
    printf("Opened subdevice at %s\n", TC358743_SUBDEV);
    
    // Step 2: Load EDID - using dynamic allocation for large files
    edid_file = fopen(EDID_FILE, "rb");
    if (!edid_file) {
        perror("Cannot open EDID file");
        close(fd_subdev);
        return -1;
    }
    
    // Get file size
    fseek(edid_file, 0, SEEK_END);
    edid_size = ftell(edid_file);
    fseek(edid_file, 0, SEEK_SET);
    
    printf("EDID file size: %zu bytes\n", edid_size);
    
    // Allocate memory for EDID
    edid_data = (uint8_t*)malloc(edid_size);
    if (!edid_data) {
        perror("Cannot allocate memory for EDID");
        fclose(edid_file);
        close(fd_subdev);
        return -1;
    }
    
    // Read the file
    size_t read_size = fread(edid_data, 1, edid_size, edid_file);
    fclose(edid_file);
    
    if (read_size != edid_size) {
        fprintf(stderr, "Failed to read entire EDID file (read %zu of %zu bytes)\n", 
                read_size, edid_size);
        free(edid_data);
        close(fd_subdev);
        return -1;
    }
    
    if (edid_size < 128) {
        fprintf(stderr, "EDID file too small (need at least 128 bytes, got %zu)\n", edid_size);
        free(edid_data);
        close(fd_subdev);
        return -1;
    }
    
    // Check if EDID size is multiple of 128
    if ((edid_size % 128) != 0) {
        printf("Warning: EDID size (%zu) is not a multiple of 128\n", edid_size);
        // We'll work with what we have, but the driver might expect multiples of 128
    }
    
    // Step 3: Fix EDID checksums
    printf("Fixing EDID checksums...\n");
    fix_edid_checksums(edid_data, edid_size);
    
    // Step 4: First, clear any existing EDID
    printf("Clearing existing EDID...\n");
    memset(&edid, 0, sizeof(edid));
    edid.pad = 0;
    edid.start_block = 0;
    edid.blocks = 0;
    edid.edid = NULL;
    
    ret = ioctl(fd_subdev, VIDIOC_S_EDID, &edid);
    if (ret == -1) {
        printf("Note: Clearing EDID failed: %s (may be normal)\n", strerror(errno));
    } else {
        printf("Cleared existing EDID\n");
    }
    
    // Give some time after clearing
    usleep(500000);
    
    // Step 5: Set new EDID
    printf("Setting new EDID (%zu bytes, %zu blocks)...\n", 
           edid_size, (edid_size + 127) / 128);
    
    memset(&edid, 0, sizeof(edid));
    edid.pad = 0;
    edid.start_block = 0;
    edid.blocks = (edid_size + 127) / 128;  // Round up to nearest block
    edid.edid = edid_data;
    
    printf("Attempting to set EDID with %u blocks (start_block=%u)...\n", 
           edid.blocks, edid.start_block);
    
    ret = ioctl(fd_subdev, VIDIOC_S_EDID, &edid);
    if (ret == -1) {
        fprintf(stderr, "VIDIOC_S_EDID failed: %s\n", strerror(errno));
        
        // Try setting block by block (some drivers require this)
        printf("Trying to set EDID block by block...\n");
        unsigned int total_blocks = (edid_size + 127) / 128;
        unsigned int blocks_to_set = total_blocks;
        
        // Some drivers might have a limit on number of blocks
        if (blocks_to_set > 4) {  // Try limiting to 4 blocks (512 bytes)
            printf("Limiting to 4 blocks (512 bytes) as some drivers have limits\n");
            blocks_to_set = 4;
        }
        
        for (unsigned int block = 0; block < blocks_to_set; block++) {
            memset(&edid, 0, sizeof(edid));
            edid.pad = 0;
            edid.start_block = block;
            edid.blocks = 1;
            edid.edid = edid_data + (block * 128);
            
            ret = ioctl(fd_subdev, VIDIOC_S_EDID, &edid);
            if (ret == -1) {
                fprintf(stderr, "VIDIOC_S_EDID for block %u failed: %s\n", 
                        block, strerror(errno));
                // Continue trying other blocks
            } else {
                printf("Successfully set EDID block %u\n", block);
            }
            usleep(100000);  // Small delay between blocks
        }
    } else {
        printf("EDID loaded successfully: %u blocks\n", edid.blocks);
    }
    
    // Free EDID data as it's no longer needed
    free(edid_data);
    edid_data = NULL;
    
    // Give time for EDID to be processed
    printf("Waiting for EDID to be processed...\n");
    usleep(1500000);  // 1.5 seconds
    
    // Step 6: Set DV BT timings for 1080p60
    printf("Setting DV BT timings for 1080p60...\n");
    memset(&timings, 0, sizeof(timings));
    timings.type = V4L2_DV_BT_656_1120;
    timings.bt.width = 1920;
    timings.bt.height = 1080;
    timings.bt.interlaced = 0;
    timings.bt.pixelclock = 148500000;
    timings.bt.hfrontporch = 88;
    timings.bt.hsync = 44;
    timings.bt.hbackporch = 148;
    timings.bt.vfrontporch = 4;
    timings.bt.vsync = 5;
    timings.bt.vbackporch = 36;
    timings.bt.standards = V4L2_DV_BT_STD_CEA861;
    timings.bt.flags = V4L2_DV_FL_REDUCED_BLANKING;
    
    ret = ioctl(fd_subdev, VIDIOC_S_DV_TIMINGS, &timings);
    if (ret == -1) {
        fprintf(stderr, "VIDIOC_S_DV_TIMINGS failed: %s\n", strerror(errno));
        
        // Try without reduced blanking
        printf("Trying without reduced blanking flag...\n");
        timings.bt.flags = 0;
        ret = ioctl(fd_subdev, VIDIOC_S_DV_TIMINGS, &timings);
        if (ret == -1) {
            fprintf(stderr, "VIDIOC_S_DV_TIMINGS (second attempt) failed: %s\n", 
                    strerror(errno));
            close(fd_subdev);
            return -1;
        }
    }
    
    printf("DV BT timings set: 1920x1080p60\n");
    
    // Final delay
    usleep(1000000);
    
    // Optional: Query and print current timings
    memset(&timings, 0, sizeof(timings));
    if (ioctl(fd_subdev, VIDIOC_G_DV_TIMINGS, &timings) == 0) {
        printf("Current timings: %ux%u%s, pixelclock: %llu\n",
               timings.bt.width, timings.bt.height,
               timings.bt.interlaced ? "i" : "p",
               timings.bt.pixelclock);
    }
    
    close(fd_subdev);
    printf("TC358743 configuration complete\n");
    return 0;
}
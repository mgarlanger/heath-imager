#include "h17disk.h"

#include <stdio.h>


static int usage(char *progName) {
	fprintf(stderr,"Usage: %s input_h17disk_file output_h17disk_file\n",progName);
	fprintf(stderr,"  Decodes the stored raw reads of every bad sector again, and saves\n");
	fprintf(stderr,"  the image with any recovered sectors. The input is not changed.\n");
	return 1;
}

int main(int argc, char *argv[]) {
    H17Disk image;

    if (argc != 3)
    {
        return usage(argv[0]);
    }

    if (!image.loadFile(argv[1]))
    {
        fprintf(stderr, "Unable to load file: %s\n", argv[1]);
        return 1;
    }

    int recovered = image.reprocessFile();
    if (recovered < 0)
    {
        fprintf(stderr, "Unable to reprocess file: %s\n", argv[1]);
        return 1;
    }

    printf("Recovered %d sector%s\n", recovered, (recovered == 1) ? "" : "s");

    if (!image.saveFile(argv[2]))
    {
        fprintf(stderr, "Unable to save file: %s\n", argv[2]);
        return 1;
    }

    return 0;
}

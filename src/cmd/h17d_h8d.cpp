
#include "h17disk.h"

#include <stdio.h>


static int usage(char *progName) {
	fprintf(stderr,"Usage: %s h17disk_file h8d_file\n",progName);
	return 1;
}

int main(int argc, char *argv[]) {
    H17Disk *image = new(H17Disk);

    if (argc < 2 || argc > 3)
    {
        usage(argv[0]);
        return 1;
    }

    std::string infile(argv[1]);

    printf("  Loading\n");
    if (!image->loadFile(infile.c_str()))
    {
        printf("Unable to load file: %s\n", infile.c_str());
        return 1;
    }
    printf("  Loaded\n");

    std::string outfile;

    if (argc == 2) 
    {
        // drop the extension, if the file name has one
        size_t dot = infile.rfind('.');
        size_t slash = infile.rfind('/');
        outfile = ((dot != std::string::npos) && ((slash == std::string::npos) || (dot > slash)))
                  ? infile.substr(0, dot) : infile;
        outfile.append(".h8d");
    }
    else
    {
        outfile.assign(argv[2]);
    }

    printf("------------------------\n");
    printf("  Read Complete\n");
    printf("------------------------\n");


    image->analyze();


    int status = 0;

    if (!image->saveAsH8D(outfile.c_str()))
    {
        printf("Unable to save file\n");
        status = 1;
    }
    
    if (image)
    {
        delete image;
    } 
    return status; 
}


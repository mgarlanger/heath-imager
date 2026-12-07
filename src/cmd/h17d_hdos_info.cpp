#include "h17disk.h"
#include "hdos.h"

#include <stdio.h>
#include <sys/stat.h>
#include <string.h>
#include <unistd.h>
#include <errno.h>
#include <filesystem>
#include <string>
namespace fs = std::filesystem;


static int usage(char *progName) {
	fprintf(stderr,"Usage: %s h17disk_file\n",progName);
	return 1;
}

int main(int argc, char *argv[]) {
    H17Disk *image = new(H17Disk);

    if (argc != 2)
    {
        usage(argv[0]);
        return 1;
    }
    if (!image->loadFile(argv[1]))
    {
        printf("Unable to open file: %s\n", argv[1]);
        return 1;
    }

    if (!HDOS::isValidImage(*image))
    {
        printf("Not an HDOS image: %s\n", argv[1]);
        return 1;
    }

    // output directory sits next to the image, named after it without the
    // extension; with no extension, add a suffix so it can't clash with the file
    fs::path dirPath(argv[1]);
    if (dirPath.has_extension())
    {
        dirPath.replace_extension();
    }
    else
    {
        dirPath += "_files";
    }
    std::string directoryName = dirPath.string();

    std::error_code ec;
    fs::path        startDir = fs::current_path(ec);
    bool            created  = (mkdir(directoryName.c_str(), 0777) == 0);

    if (!created && (errno != EEXIST))
    {
        printf("Unable to create directory: %s (%s)\n", directoryName.c_str(), strerror(errno));
        return 1;
    }
    if (chdir(directoryName.c_str()) != 0)
    {
        printf("Unable to change to directory: %s (%s)\n", directoryName.c_str(), strerror(errno));
        return 1;
    }

    printf("Output directory: %s\n", directoryName.c_str());

    HDOS *hdos = new HDOS(image);

    if (!hdos->dumpInfo())
    {
        // don't leave behind an empty directory this run created
        if (created && !startDir.empty() && (chdir(startDir.c_str()) == 0))
        {
            fs::remove(dirPath, ec);
        }
        return 1;
    }

    return 0;
}

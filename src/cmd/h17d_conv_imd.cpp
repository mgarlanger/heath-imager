
#include "h17disk.h"
#include "cpm.h"
#include "hdos.h"
#include "h17block.h"

#include <stdio.h>
#include <sys/stat.h>
#include <string.h>
#include <unistd.h>
#include <filesystem>
#include <errno.h>
namespace fs = std::filesystem;


bool validProgramName = false;

static int usage(char *progName)
{
	fprintf(stderr,"Usage: %s h17disk_file\n",progName);
	return 1;
}


bool
writeLabel(H17Disk *image)
{

    H17Block* block = image->getH17Block(H17Disk::LabelBlock_c);

    if (!block)
    {
        printf("No label block\n");
        return false;
    }

    uint32_t size = block->getDataSize();

    // disregard if only a null character
    if (size < 2)
    {
        printf("No data in label block\n");
        return false;
    }

    uint8_t *data = block->getData();

    FILE *labelFile = fopen("disk.label", "w");

    if (!labelFile)
    {
        printf("unable to open label file\n");
        return false;
    }

    fwrite(data, size-1, 1, labelFile);
    return true;
}


int
main(int argc, char *argv[])
{
    std::string prog_name(fs::path(argv[0]).filename());

    if (prog_name == "h8d_to_imd")
    {
        printf("It's h8d\n");
        return 0;
    }
    else if (prog_name == "h17v1_to_imd")
    {
        printf("It's h17v1\n");
        return 0;
    }
    else if (prog_name == "h17v2_to_imd")
    {
        printf("It's h17v2\n");
        return 0;
    }
    else
    {
        printf("No match: %s\n", prog_name.c_str());
        return 0;
    }

    if (argc != 2)
    {
        usage(argv[0]);
        return 1;
    }

    H17Disk *image = new(H17Disk);
    if (!image->loadFile(argv[1]))
    {
        printf("Unable to open file: %s\n", argv[1]);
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

    if ((mkdir(directoryName.c_str(), 0777) != 0) && (errno != EEXIST))
    {
        printf("Unable to create directory: %s (%s)\n", directoryName.c_str(), strerror(errno));
        return 1;
    }
    if (chdir(directoryName.c_str()) != 0)
    {
        printf("Unable to change to directory: %s (%s)\n", directoryName.c_str(), strerror(errno));
        return 1;
    }

    //printf("------------------------\n");
    //printf("  Read Complete\n");
    //printf("------------------------\n");
    printf(" directoryName: %s\n", directoryName.c_str());


    bool isValidCPM = CPM::isValidImage(*image);
    bool isValidHDOS = HDOS::isValidImage(*image);

    printf("isValidCPM: %d, isValidHDOS: %d\n", isValidCPM, isValidHDOS);

    writeLabel(image);
    if (isValidHDOS)
    {
        if (isValidCPM)
        {
            // both are valid, create hdos directory, chdir
            mkdir("hdos", 0755);
            chdir("hdos");
        }
        HDOS *hdos = new HDOS(image);
        // extract files
        hdos->dumpInfo();

    }

    if (isValidCPM)
    {

        if (isValidHDOS)
        {
            // chmod back to original
            chdir("..");
            // create cpm directory, chdir
            mkdir("cpm", 0755);
            chdir("cpm");
        }

        CPM *cpm = new CPM(image);

        // extract CPM files
        cpm->saveAllFiles();
    }

    return 0;
}


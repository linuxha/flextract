/*
 * FLEXTRACT
 * A tool for extracting files from FLEX floppy images
 * By Daniel Tufvesson 2015-2020
 *
 * http://www.waveguide.se/?article=reading-flex-disk-images
 */

#include <stddef.h>
#include <stdlib.h>
#include <stdio.h>
#include <string.h>

#include <unistd.h> // for getopt()
#include <stdint.h>

// typedef unsigned char u_ byte;
typedef unsigned char bool;

#define true 1
#define false 0

/*
 * FLEX sector size
 */
#define SECTOR_SIZE 256

/*
// 5"
#define SECTORPERTRACK 10
#define SECTORPERTRACK 18
#define SECTORPERTRACK 20
#define SECTORPERTRACK 36
// 8"
#define SECTORPERTRACK 15
#define SECTORPERTRACK 26
#define SECTORPERTRACK 30
#define SECTORPERTRACK 52
*/

/*
 * Global variables
 */
uint8_t *dskFileData;
int dskFileSize;
int dskTracks;
int dskSectors;
uint8_t sector[SECTOR_SIZE];

/*
 * Definition of SIR sector structure
 */
#define SIR_SECTOR_PADDING 16

typedef struct{
    char    volLabel[11];
    uint8_t volNumberHi;
    uint8_t volNumberLo;
    uint8_t firstFreeTrack;
    uint8_t firstFreeSector;
    uint8_t lastFreeTrack;
    uint8_t lastFreeSector;
    uint8_t freeSectorsHi;
    uint8_t freeSectorsLo;
    uint8_t dateMonth;
    uint8_t dateDay;
    uint8_t dateYear;
    uint8_t endTrack;
    uint8_t endSector;
} SIR_struct;

/*
 * Definition of directory entry
 */
#define DIR_SECTOR_PADDING 16

typedef struct{
    char    fileName[8];
    char    fileExt[3];
    uint8_t unused1;
    uint8_t unused2;
    uint8_t startTrack;
    uint8_t startSector;
    uint8_t endTrack;
    uint8_t endSector;
    uint8_t totalSectorsHi;
    uint8_t totalSectorsLo;
    uint8_t randomFileFlag;
    uint8_t unused3;
    uint8_t dateMonth;
    uint8_t dateDay;
    uint8_t dateYear;
} DIR_struct;

/*
 * Cleanly exit program
 */
void
program_exit(int rc){
    free(dskFileData);
    exit(rc);
}

/*
 * Calculate image structure based on file size, sector size and FLEX linking bytes
 */
bool calcDiskStructure(){
    int i, tr, se;
    // Check if file big enough to be a disk image
    if(dskFileSize < SECTOR_SIZE*10)
        return false;
  
    // Method 1 - Follow entire sector chain on disk
    tr = 0;
    for(i = SECTOR_SIZE*2; i < dskFileSize; i = i + SECTOR_SIZE){
        if(dskFileData[i] > tr && dskFileData[i] - tr == 1)
            tr = dskFileData[i];
    }
    dskTracks = tr+1;
    dskSectors = dskFileSize/dskTracks/SECTOR_SIZE;

    printf("* dskTracks:  %02x\n", dskTracks);
    printf("* dskSectors: %02x\n", dskSectors);

    if(dskTracks*dskSectors*SECTOR_SIZE == dskFileSize)
        return true;

    // Method 2 - Find the longest consecutive sector chain on one track
    se = 0;
    dskSectors = 0;
    for(i = SECTOR_SIZE*2; i < dskFileSize - SECTOR_SIZE; i = i + SECTOR_SIZE){
        if(dskFileData[i+1] == se + 1)
            se++;
        else if(se > dskSectors){
            dskSectors = se;
            se = 0;
        }
    }
    if(dskSectors){
        dskTracks = dskFileSize/dskSectors/SECTOR_SIZE;
        if(dskTracks*dskSectors*SECTOR_SIZE == dskFileSize)
            return true;
    }

    // Method 3 - Determine geometry based on SIR information
    dskTracks  = dskFileData[SECTOR_SIZE*2 + SIR_SECTOR_PADDING + 22];
    dskSectors = dskFileData[SECTOR_SIZE*2 + SIR_SECTOR_PADDING + 23];

    if(dskTracks >= 52 && dskSectors >= 10) /* was 34 */
        return true;

    return false;
}

/*
 * Return a specific sector from the loaded image
 */
void readSector(void *data, int track, int sector){
    printf("  Track:      %02x\n", track);
    printf("  DskTracks:  %02x\n", dskTracks);
    printf("  Sector:     %02x\n", sector);
    printf("  DskSectors: %02x\n", dskSectors);
    printf("  Offset:     %02x\n", track*dskSectors*SECTOR_SIZE+(sector-1)*SECTOR_SIZE);
    printf("  Tr*Se*256:  %02x\n", track*sector*SECTOR_SIZE);

    if(track < dskTracks && sector <= dskSectors) {
        printf("  Big memcpy\n");
        memcpy(data, &dskFileData[track*dskSectors*SECTOR_SIZE+(sector-1)*SECTOR_SIZE], SECTOR_SIZE);
    } else {
        printf("  memset\n");
        memset(data,0,SECTOR_SIZE);
    }
}

/*
 * Print a sector as a HEX + ASCII dump
 */
void printSector(void *data){
    int i, j;
    uint8_t *d;
    d = data;
    for(i = 0; i < 16; i++){
        for(j = 0; j < 16; j++)
            printf("%0.2X ", d[i*8+j]);
        for(j = 0; j < 16; j++)
            if(d[i*8+j] > 0x1F && d[i*8+j] < 0x7f)
                printf("%c", d[i*8+j]);
            else
                printf(".");
        printf("\n");
    }
}

/*
 * Calcuate size of given file
 */
int getFileSize(FILE *fp){
    int fSize;
    int oPos; 

    oPos = ftell(fp);
    fseek(fp,0,SEEK_END);
    fSize = ftell(fp);
    fseek(fp,oPos,SEEK_SET);

    return fSize;
}

/*
 * Print FLEX volume label
 */
void printVolumeLabel(uint8_t *s){
    int i;
    for(i = 0; i < 11; i++)
        if(s[i] > 0x1f && s[i] < 0x7f)
            printf("%c",s[i]);
}

/*
 * Print FLEX file name (name + ext)
 */
void printFileName(uint8_t *s, uint8_t *e){
    int i,n;
    n = 0;
    for(i = 0; i < 8; i++)
        if(s[i] > 0x2f && s[i] < 0x7f)
            printf("%c",s[i]);
        else
            n++;
    printf(".");
    for(i = 0; i < 3; i++)
        if(e[i] > 0x1F && e[i] < 0x7f)
            printf("%c",e[i]);
        else
            n++;
    for(i = 0; i < n; i++)
        printf(" ");
}

/*
 * Compare a FLEX file name with given filename string
 */
bool
matchFileName(uint8_t *n, uint8_t *e, unsigned char *fname){
    int i;
    unsigned char name[13], cs[2];

    name[0] = 0;
    cs[1]   = 0;

    // Convert FLEX file name to string, remove non-printable characters    
    for(i = 0; i < 8; i++) {
        if(n[i] > 0x2f && n[i] < 0x7f) {
            cs[0] = n[i];
            strcat(name, cs);
        }
    }
    
    strcat(name,".");
    
    // Convert FLEX file extension to string, remove non-printable characters
    for(i = 0; i < 3; i++) {
        if(e[i] > 0x2f && e[i] < 0x7f) {
            cs[0] = e[i];
            strcat(name,cs);
        }
    }
    if(strcmp(name, fname) == 0) {
        return true;
    }

    return false;
}

/*
 * Export RAW file starting at track/sector
 */
int exportFile(FILE *outFile, uint8_t startTrack, uint8_t startSector, bool checkSequence){
    // Loop through file sector chain
    int i;
    int t = startTrack;
    int s = startSector;
    int seq = 1;

    while(1){
        readSector(&sector, t, s);

        for(i = 0; i < 4; i++) {
            printf("%02x ", sector[i]);
        }
        printf("\n");
        for(i = 0; i < 256; i++) {
            printf("%02x ", sector[i]);
        }
        printf("\n");

        // Write sector to file (starting at byte offset 4 sector[4])
        for(i = 4; i < SECTOR_SIZE; i++)
            fputc(sector[i], outFile);

        printf("FTrack: %02x\n", sector[0]);
        printf("FSctor: %02x\n", sector[1]);

        // Prepare for next sector
        if(t == sector[0] && s == sector[1]) return seq; // Faulty chain?

        t = sector[0];
        s = sector[1];

        if(t == 0 && s == 0) // End of file?
            break;

        if(checkSequence)
            if(seq == sector[2]*256+sector[3]) // Verify sector sequence
                seq++;
            else
                break;
    }

    return seq;
}

/*
 * Export ASCII text file starting at track/sector
 */
int exportTextFile(FILE *outFile, uint8_t startTrack, uint8_t startSector, bool checkSequence){
    // Loop through file sector chain
    int i,j;
    int t = startTrack;
    int s = startSector;
    int seq = 1;
    uint8_t last_char = 0;
    bool spacecomp = 0;

    printf("STrack: %02x\n", t);
    printf("SSctor: %02x\n", s);

    while(1){
        readSector(&sector,t,s);

        for(i = 0; i < 4; i++) {
            printf("%02x ", sector[i]);
        }
        printf("\n");
        for(i = 0; i < 256; i++) {
            printf("%02x ", sector[i]);
        }
        printf("\n");

        printf("FTrack: %02x\n", sector[0]);
        printf("FSctor: %02x\n", sector[1]);

        // Write sector to file and parse as text file
        for(i = 4; i < SECTOR_SIZE; i++){
            if(spacecomp){
                for(j = 0; j < sector[i]; j++)
                    fputs(" ",outFile);
                spacecomp = 0;
            }
            else
                switch(sector[i]){
                case 0x0A: // New line
                    if(last_char != 0x0D)
                        fputs("\n",outFile);
                    break;
                case 0x0D: // New line
                    if(last_char != 0x0A)
                        fputs("\n",outFile);
                    break;
                case 0x09: // Space compression (0x09+nn = add nn spaces)
                    spacecomp = 1;
                    break;
                default: // Printable ASCII char
                    if(sector[i] > 0x1F && sector[i] < 0x7F)
                        fputc(sector[i],outFile);
                    break;
                }
            last_char = sector[i];
        }
        // Prepare for next sector
        if(t == sector[0] && s == sector[1]) return seq; // Faulty chain?
        t = sector[0];
        s = sector[1];
        if(t == 0 && s == 0) // End of file?
            break;
        if(checkSequence)
            if(seq == sector[2]*256+sector[3]) // Verify sector sequence
                seq++;
            else
                break;
    }
    return seq;
}

/*
 * Program begin here
 */
int main(int argc, char **argv){
    FILE *dskFile, *outFile;

    SIR_struct *sir;
    DIR_struct *dir;

    bool flag_verbose = false,
         flag_list    = true,
         flag_onecol  = false,
         flag_extract = false,
         flag_text    = false,
         flag_debug   = false;

    // Using getopt() to parse command line arguments verbose, list, onecol, extract, text, debug
    int opt;
    while((opt = getopt(argc, argv, "vl1xth?")) != -1) {
        switch(opt) {
        case 'v':
            flag_verbose = true;
            break;
        case 'l':
            flag_list    = true;
            break;
        case '1':
            flag_onecol  = true;
            break;
        case 'x':
            flag_extract = true;
            break;
        case 't':
            flag_text    = true;
            break;
        case 'd':
            flag_debug   = true;
            break;
        default:
            printf("Usage: flextract <image file> [options] [file name] [output file]\n",argv[0]);
            printf("Options: v - Verbose\n");
            printf("         l - List directory\n");
            printf("         1 - List directory as single column\n");
            printf("         x - Extract file\n");
            printf("         t - Do FLEX text to ASCII conversion\n");
            printf("         d - Print SIR/DIR sector dumps\n");
            printf("Output file \"-\" means console (stdout)\n");
            printf("Version 1.5 by Daniel Tufvesson 2015-2020\n");
            program_exit(-1);
        }
    }

    if(flag_verbose) {
        printf("FLEXTRACT - A tool for extracting files from FLEX floppy images\n");
    }

    // Arguments are done, if flag_extract is set, we need to have 5 arguments (image file, options, file name, output file)
    if(flag_extract && argc < 5){
        printf("Parameter(s) missing\n");
        program_exit(-1);
    }

    // Open image file
    if( (dskFile = fopen( argv[1], "rb")) == NULL ){
        printf("Unable to open image file\n");
        program_exit(-1);
    }

    // Read image file
    dskFileSize = getFileSize(dskFile);
    printf("dskFile Size:  %d\n", dskFileSize);

    if(flag_verbose) {
        printf("Image size is %d bytes - ", dskFileSize);
    }

    dskFileData = (uint8_t*) malloc(dskFileSize);

    if(!dskFileData){
        printf("Unable to allocate memory\n");
        fclose(dskFile);
        program_exit(-2);
    }

    // Read the entire image file into memory
    if(fread(dskFileData,1,dskFileSize,dskFile)!=(size_t)dskFileSize){
        free(dskFileData);
        printf("Unable to read file\n");
        fclose(dskFile);
        program_exit(-2);
    }
    fclose(dskFile);

    // Determine image file structure
    if(!calcDiskStructure()){
        printf("Unable to determine image structure\n");
        program_exit(-3);
    }

    if(flag_verbose)
        printf("%u tracks, %u sectors/track\n", dskTracks, dskSectors);

    // Read SIR as track 0 sector 3
    readSector(&sector, 0, 3);
    if(flag_debug){
        printf(" -- Track 0 Sector 3 --\n");
        printSector(&sector);
    }
    sir = (void*) &sector[SIR_SECTOR_PADDING];

    if(flag_list){
        printf("\nVolume label     ");
        printVolumeLabel(sir->volLabel);
        printf("\n");
        printf("Volume number    %02X%02X\n",sir->volNumberHi,sir->volNumberLo);
        printf("Free area        t%u s%u - t%u s%u\n",
               sir->firstFreeTrack, sir->firstFreeSector,
               sir->lastFreeTrack, sir->lastFreeSector);
        printf("Free sectors     %u\n",sir->freeSectorsHi*256+sir->freeSectorsLo);
        printf("End sector       t%u s%u\n", sir->endTrack, sir->endSector);
        printf("Creation date    %02u-%02u-%02u\n\n",sir->dateYear,sir->dateMonth,sir->dateDay);
    }

    // Read DIR starting at track 0 sector 5
    int i,j,t,s,file_t,file_s,file_size;
    t = 0; s = 5; // Start of directory
    file_t = 0; file_s = 0;
    if(flag_list)
        printf("NAME           START     END        SIZE    DATE       FLAG\n");
    while(1){
        readSector(&sector,t,s);

        if(flag_debug){
            printf(" -- Track %d Sector %d --\n",t,s);
            printSector(&sector);
        }

        for(j = 0; j <= SECTOR_SIZE-sizeof(DIR_struct); j = j + sizeof(DIR_struct)){
            dir = (void*)&sector[j+DIR_SECTOR_PADDING];

            if(dir->fileName[0] != 0xFF && strlen(dir->fileName)){ // Valid directory entry?

                if(flag_extract && matchFileName(dir->fileName, dir->fileExt, argv[3])) { // Filename match?
                    file_t = dir->startTrack;
                    file_s = dir->startSector;
                    file_size = dir->totalSectorsHi*SECTOR_SIZE+dir->totalSectorsLo;
                }

                if(flag_list || flag_onecol){
                    printFileName(dir->fileName, dir->fileExt);
                    if(flag_list)
                        printf("   t%02u s%02u - t%02u s%02u   %#5u   %#3u-%02u-%02u   %02X\n",
                               dir->startTrack, dir->startSector,
                               dir->endTrack, dir->endSector,
                               dir->totalSectorsHi*SECTOR_SIZE+dir->totalSectorsLo,
                               dir->dateYear,dir->dateMonth,dir->dateDay,
                               dir->randomFileFlag);
                    else
                        printf("\n");
                }
            }
        }

        if(t == sector[0] && s == sector[1]) // Faulty chain? (prevent infinite loop)
            break;
        t = sector[0];
        s = sector[1];
        if(t == 0 && s == 0) // End of directory?
            break;
    }

    if(flag_list)
        printf("\n");
  
    // Extract file from image
    int seq;
    if(flag_extract){
        if(file_t == 0){
            printf("File %s not found\n", argv[3]);
            program_exit(-3);
        }

        //
        // Here's where we start the extract?
        //
        if(flag_verbose)
            printf("Extracting file %s\n", argv[3]);

        // Open and create desination file
        // File name "-" outputs to standard output instead of file

        if(strcmp(argv[4],"-") == 0){
            outFile = stdout;
        } else {
            if( (outFile = fopen( argv[4], "wb")) == NULL ){
                printf("Unable to create file\n");
                program_exit(-1);
            }
        }

        //
        // Here's the extract
        //
        if(flag_text)
            seq = exportTextFile(outFile,file_t,file_s,true);
        else
            seq = exportFile(outFile, file_t, file_s, true);

        if(outFile != 0 && outFile != stdout)
            fclose(outFile);

        if(flag_verbose)
            printf("%u sectors read\n", seq);

        if(seq != file_size){
            printf("Start: %d\n", file_t);
            printf("End:   %d\n", file_s);
            printf("Seq:   %d\n", seq);
            printf("FLS:   %d\n", file_size);

            printf("File length mis-match\n");
            program_exit(-4);
        }
    }

    program_exit(0);
} // Fini main

/*
*/

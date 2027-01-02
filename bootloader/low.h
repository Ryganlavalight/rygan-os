// The BIOS can only load RYGAN to the first 640 KB of the memory, and some of that is its own. So the first 512 bytes load so many
// sectors behind themselves, up to LOW_END. What's missing then goes beyond that, to where it would be if all of it had moved up by HIGH.
#define LOW_END 0x90000
#define LOW     ((LOW_END - 0x7e00) / 512)
#define HIGH    0x2000000  // 32 MB. What RYGAN needs at its own place ends before that
#define TRACK   18         // how many sectors of 512 bytes a track of a floppy disk has on each side. The CD has RYGAN as one

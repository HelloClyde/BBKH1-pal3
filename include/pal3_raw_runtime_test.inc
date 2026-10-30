/* Complete-game A/B fixture only. Ordinary file I/O selects equal-image
 * kernels; no injected code, RAM writes, new keys or production UI. */
volatile u32 pal3_raw_runtime_mode;
static u32 pal3_raw_runtime_initialized;
static void pal3_raw_runtime_load(void)
{
    u32 disk[4]={0};pal3_raw_runtime_initialized=1u;
    int file=pal3_asset_open_file("A:\\PAL3\\RSMODE.P3T");
    if(!bda_fs_file_is_valid(file))return;
    int count=bda_fs_read_raw(file,disk,sizeof(disk));
    (void)bda_fs_close_raw(file);
    if(count==(int)sizeof(disk) && disk[0]==0x5033524du && disk[1]==1u &&
       disk[2]<=2u && disk[3]==(disk[0]^disk[1]^disk[2]))pal3_raw_runtime_mode=disk[2];
}

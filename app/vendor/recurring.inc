/* Retain anti-aliased coverage for animated strokes across successive
   gear changes.
   Color and alpha remain live. A hash collision cannot select an entry
   without an exact match against the entire serialized coverage key. */
static CoverageSlot poses[2][128];
static size_t pose_bytes[2];
static void release_poses(void){
    for(int i=0;i<2;i++)for(int j=0;j<128;j++)free(poses[i][j].entry);
    memset(pose_bytes,0,sizeof pose_bytes);memset(poses,0,sizeof poses);
}
static CoverageSlot *pose_slot(const unsigned char *raw,size_t len,int index){
    unsigned h=2166136261u;
    /* The dashes mostly vary by transform, the circles by radius.
       Sample bytes for indexing only. The caller compares the full key. */
    for(size_t j=0;j<len;j+=3)h=(h^raw[j])*16777619u;
    h^=h>>16;h*=0x85ebca6bu;h^=h>>13;
    return &poses[index][h%128];
}

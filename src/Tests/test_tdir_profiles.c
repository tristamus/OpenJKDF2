/* Test the same record encoder and parser as jkPlayer without any game assets.
 * cc -std=c11 -O2 -Isrc src/Tests/test_tdir_profiles.c -o /tmp/tdir-profiles
 */
#include "World/jkTdir.h"
#ifdef NDEBUG
#error "TDiR profile regression checks require assertions"
#endif
#include <assert.h>
#include <stdio.h>
int jkTdir_active=1;
int jkTdir_values[JKT_FIELDS];

int main(void)
{
    char line[18]="tdir1: ";
    int expected[JKT_FIELDS]={0};
    unsigned long long count=0;
    jkTdir_Reset();
    jkTdir_Encode(line+7);
    assert(!strcmp(line,"tdir1: 0206666150"));
    for (int i=0; i<JKT_FIELDS; ++i) {
        assert(jkTdir_count[i] == (i==7?2:8));
        char saved=line[7+i];
        line[7+i]='0'+jkTdir_count[i];
        assert(!jkTdir_Read(line));
        line[7+i]=saved;
    }
    assert(jkTdir_IsMarker("tdir-fighters-v1") && jkTdir_IsMarker("tdir-fighters-v1\r"));
    assert(!jkTdir_IsMarker("") && !jkTdir_IsMarker("tdir-fighters-v") && !jkTdir_IsMarker("tdir-fighters-v10"));
    assert(!jkTdir_Read("tdir1: 0"));
    assert(!jkTdir_Read("tdir1: 1000000000z"));
    assert(!jkTdir_Read("tdir2: 0100000000"));
    assert(!jkTdir_Read("tdir1: 0000A00000"));
    jkTdir_Encode(line+7);
    assert(!strcmp(line,"tdir1: 0206666150"));
    for (;;) {
        memcpy(jkTdir_values, expected, sizeof(expected));
        jkTdir_Encode(line+7);
        memset(jkTdir_values, -1, sizeof(expected));
        assert(jkTdir_Read(line));
        assert(!memcmp(jkTdir_values,expected,sizeof(expected)));
        ++count;
        int i=0;
        for (;i<JKT_FIELDS;i++) {
            if (++expected[i] < jkTdir_count[i]) break;
            expected[i]=0;
        }
        if (i==JKT_FIELDS) break;
    }
    assert(count==268435456ULL);
    printf("%llu valid TDiR records round-tripped. Malformed cases rejected.\n",count);
    return 0;
}

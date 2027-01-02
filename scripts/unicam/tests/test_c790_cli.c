#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "../amiga/c790_cli.h"

int main(void)
{
    const char *names[]={"DISPLAYOVERLAP","DISPLAYFLIP","DISPLAYFRESH","DISPLAYFRAME","DISPLAYTEST","SCREENFOLLOW","SCREENOWNER","SCREENPOLICY","SCREENSETTLE","SCREENLINK","SCREENWATCH","SCREENTEST","MMIO","READID","INIT","STATUS","RXCHECK",
                        "RXTRIAL","RXPHY","DMAINFO","DMAAUDIT","CAPTURE","BOOTFRAME","RUNTIMEAUDIT","RUNTIMECAPTURE","RESTARTAUDIT","RESTARTSTAGE","RESTARTCAPTURE","RESTARTPAIR","RESTARTRUN","RESTARTLONG","RESTARTVIEW","RESTARTOVERLAP","RESTARTDRAIN","RESTARTDRAW","RESTARTLIVE","RESTARTPIPE","RESTARTFAST","RESTARTTIMED","RESTARTTIMEDBYTE","RESTARTMICRO","RESTARTHANDOFF","RESTARTQUICK","RESTARTSPIN","RESTARTCADENCE","RESTARTEDGE","RESTARTPHASE","RESTARTREARM","RESTARTEARLY","RESTARTEARLYLONG","RESTARTEARLYCOPY","RESTARTEARLYRGB","RESTARTEARLYVIEW","RESTARTEARLYSTRESS"};
    unsigned total=0;
    for(unsigned i=0;i<sizeof(names)/sizeof(names[0]);++i) {
        unsigned n=(unsigned)strlen(names[i]);
        char arg[n+2u]; /* command, invalid suffix, terminating NUL */
        for(unsigned bits=0;bits<(1u<<n);++bits) {
            for(unsigned k=0;k<n;++k)
                arg[k]=(char)(names[i][k]+((bits&(1u<<k))?'a'-'A':0));
            arg[n]=0;
            for(unsigned j=0;j<sizeof(names)/sizeof(names[0]);++j)
                assert(c790_cli_match(arg,names[j])==(i==j));
            ++total;
        }
        assert(!c790_cli_match("",names[i]));
        arg[n-1]=0;
        assert(!c790_cli_match(arg,names[i]));
        strcpy(arg,names[i]);
        strcat(arg,"x");
        assert(!c790_cli_match(arg,names[i]));
    }
    assert(!c790_cli_match(" init","INIT"));
    assert(!c790_cli_match("INIT ","INIT"));
    assert(!c790_cli_match("IN\xc9T","INIT"));
    printf("CM5-U5C: %u command case combinations and invalid commands passed\n",total);
    return 0;
}

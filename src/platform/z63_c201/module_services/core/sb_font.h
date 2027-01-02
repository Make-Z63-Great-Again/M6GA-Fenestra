/* SB04: C2.01 HIF fid 2. Only a checked index is compiled into the Port.
 * Render in the scene worker under its lock, never in the capture hook. */
#include "sb_index.h"
typedef struct {int x,y,on;} SbPoint;
static uint8_t sb_ink[11][16][8], sb_ready[11];
static uint16_t sb_scan[32];
static SbPoint sb_pt[70];
static void sb_edge(SbPoint p,SbPoint q){
    if(p.y==q.y)return;
    if(p.y>q.y){SbPoint swap=p;p=q;q=swap;}
    for(int j=0;j<32;j++){
        int y=1760-32-j*64;
        if(y<p.y||y>=q.y)continue;
        int x=p.x+(q.x-p.x)*(y-p.y)/(q.y-p.y);
        unsigned stop=x<=32?0u:x>=1024?16u:(unsigned)(x+31)/64u;
        sb_scan[j]^=(uint16_t)((1u<<stop)-1u);
    }
}
static void sb_arc(SbPoint a,SbPoint b,SbPoint c){
    SbPoint last=a;
    for(int i=1;i<=6;i++){
        int j=6-i;
        SbPoint p={(j*j*a.x+2*j*i*b.x+i*i*c.x)/36,(j*j*a.y+2*j*i*b.y+i*i*c.y)/36,1};
        sb_edge(last,p);last=p;
    }
}
static int sb_delta(const volatile uint8_t *p,unsigned n){
    return n==1u?(int)(int8_t)p[0]:(int)(int16_t)((unsigned)p[0]|(unsigned)p[1]<<8);
}
static int sb_glyph(unsigned d){
    if(d>10)return 0;
    if(sb_ready[d])return 1;
    unsigned n=index04[d].points,k=index04[d].contours,len=index04[d].bytes;
    if(!n||n>70||!k||k>3||len>240)return 0;
    const volatile uint8_t *buf=fw_view(UINT64_C(0x42c681a8)+index04[d].offset,len);
    if(!buf||buf[0]!=n||buf[1])return 0;
    unsigned flags=k+1,at=flags+(n+7)/8;
    if(at+2>len)return 0;
    unsigned runs=(unsigned)buf[at]|(unsigned)buf[at+1]<<8,ctrl=at+2;
    at=ctrl+runs;
    if(at>len)return 0;
    unsigned used=0;int x=0,y=0;
    for(unsigned r=0;r<runs;r++){
        unsigned v=buf[ctrl+r],dx=v&128u?1u:2u,dy=v&64u?1u:2u;
        for(unsigned i=0;i<=(v&63u);i++){
            if(at+dx+dy>len||used>=n)return 0;
            x+=sb_delta(buf+at,dx);y+=sb_delta(buf+at+dx,dy);at+=dx+dy;
            if(x<0||x>1024||y< -288||y>1760)return 0;
            sb_pt[used]=(SbPoint){x,y,(buf[flags+used/8]>>(used%8))&1};used++;
        }
    }
    if(at!=len||used!=n)return 0;
    for(unsigned j=0;j<32;j++)sb_scan[j]=0;
    unsigned start=0;
    for(unsigned c=0;c<k;c++){
        unsigned end=c+1==k?n-1:buf[2+c];
        if(end>=n||start>=end||!sb_pt[start].on)return 0;
        SbPoint cur=sb_pt[start];
        for(unsigned t=start+1;t<=end+1;t++){
            SbPoint b=sb_pt[t>end?start:t];
            if(b.on){sb_edge(cur,b);cur=b;continue;}
            SbPoint z=sb_pt[t==end?start:t+1];
            if(!z.on)z=(SbPoint){(z.x+b.x)/2,(z.y+b.y)/2,1};
            else t++;
            sb_arc(cur,b,z);cur=z;
        }
        start=end+1;
    }
    for(unsigned j=0;j<16;j++)for(unsigned i=0;i<8;i++){
        unsigned hits=0;
        for(unsigned a=0;a<2;a++)for(unsigned b=0;b<2;b++)
            hits+=((unsigned)sb_scan[2*j+a]>>(2*i+b))&1u;
        sb_ink[d][j][i]=(uint8_t)(22+58*hits);
    }
    sb_ready[d]=1;return 1;
}
static unsigned sb_char(unsigned d,unsigned i){
    if(d==100)return 10;
    if(!d)return 0;
    return !i?10:i==1?d/10:d%10;
}
static uint8_t sb_luma(unsigned d,unsigned x,unsigned y){
    if(y>=16u || x>=26u || d>100u)return 22;
    unsigned cells=d==100||!d?2u:3u;
    unsigned margin=13-4*cells;
    if(x<margin||x>=26-margin)return 22;
    x-=margin;
    return sb_ink[sb_char(d,x/8)][y][x%8];
}

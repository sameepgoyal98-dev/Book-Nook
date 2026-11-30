#include "reader.h"
#define MAX_FILE (384*1024*1024)
#define MAX_ENTRY (32*1024*1024)
#define MAX_TOTAL_TEXT (36*1024*1024)
typedef struct {char *name;D compressed,plain,offset,crc;int method,flags;} Entry;
struct Archive {Bytes file;Entry *entries;int count;char path[4096],encoded[4096];};
static unsigned u16(const B*p){return p[0]|((unsigned)p[1]<<8);}
static D u32(const B*p){return u16(p)|((D)u16(p+2)<<16);}
static int inside(size_t start,size_t len,size_t size){return start<=size && len<=size-start;}
/* Canonical Huffman codes are decoded in transmission order. All output is bounded by the ZIP directory. */
typedef struct {const B *p,*end;D hold;int available,bad;} Bits;
static unsigned take(Bits*b,int n){
    while(b->available<n){if(b->p==b->end){b->bad=1;return 0;}b->hold|=(D)*b->p++<<b->available;b->available+=8;}
    unsigned v=b->hold&((1u<<n)-1);b->hold>>=n;b->available-=n;return v;
}
typedef struct {unsigned short counts[16],symbols[288];} Tree;
static int make_tree(Tree*t,const B*l,int n){
    memset(t,0,sizeof(*t));for(int i=0;i<n;i++){if(l[i]>15)return 0;t->counts[l[i]]++;}
    int left=1,offset[16]={0};for(int i=1;i<=15;i++){left=left*2-t->counts[i];if(left<0)return 0;}
    for(int i=1;i<15;i++)offset[i+1]=offset[i]+t->counts[i];
    for(int i=0;i<n;i++)if(l[i])t->symbols[offset[l[i]]++]=(unsigned short)i;
    return 1;
}
static int symbol(Bits*b,const Tree*t){
    int code=0,first=0,index=0;
    for(int len=1;len<=15;len++){
        code|=(int)take(b,1);int count=t->counts[len];
        if(!b->bad&&code>=first&&code-first<count)return t->symbols[index+code-first];
        index+=count;first=(first+count)<<1;code<<=1;
    }
    b->bad=1;return -1;
}
static int trees(Bits*b,Tree*lit,Tree*dist,int type){
    B lengths[320]={0};int nn,nd;
    if(type==1){
        nn=288;nd=32;
        for(int i=0;i<288;i++)lengths[i]=i<144?8:i<256?9:i<280?7:8;
        memset(lengths+288,5,32);
    }else{
        static const B order[]={16,17,18,0,8,7,9,6,10,5,11,4,12,3,13,2,14,1,15};
        nn=257+(int)take(b,5);nd=1+(int)take(b,5);int nc=4+(int)take(b,4);
        if(nn>286)return 0;
        Tree codes;B cl[19]={0};for(int i=0;i<nc;i++)cl[order[i]]=(B)take(b,3);
        if(b->bad||!make_tree(&codes,cl,19))return 0;
        for(int i=0;i<nn+nd;){
            int k=symbol(b,&codes);if(k<0)return 0;
            if(k<16){lengths[i++]=(B)k;continue;}
            if(k==16&&!i)return 0;
            int run=k==16?3+(int)take(b,2):k==17?3+(int)take(b,3):11+(int)take(b,7);
            if(b->bad||run>nn+nd-i)return 0;
            B v=k==16?lengths[i-1]:0;memset(lengths+i,v,(size_t)run);i+=run;
        }
    }
    return lengths[256]&&make_tree(lit,lengths,nn)&&make_tree(dist,lengths+nn,nd);
}
static int inflate_raw(const B*in,size_t ins,B*out,size_t outsize){
    static const unsigned short lengthBase[]={3,4,5,6,7,8,9,10,11,13,15,17,19,23,27,31,35,43,51,59,67,83,99,115,131,163,195,227,258};
    static const B lengthExtra[]={0,0,0,0,0,0,0,0,1,1,1,1,2,2,2,2,3,3,3,3,4,4,4,4,5,5,5,5,0};
    static const unsigned short distBase[]={1,2,3,4,5,7,9,13,17,25,33,49,65,97,129,193,257,385,513,769,1025,1537,2049,3073,4097,6145,8193,12289,16385,24577};
    Bits b={in,in+ins,0,0,0};size_t pos=0;int final;
    do{
        final=(int)take(&b,1);int type=(int)take(&b,2);if(b.bad||type==3)return 0;
        if(!type){take(&b,b.available%8);unsigned n=take(&b,16),rev=take(&b,16);if(b.bad||(n^rev)!=65535||n>outsize-pos)return 0;
            for(unsigned i=0;i<n;i++)out[pos++]=(B)take(&b,8);
        }else{
            Tree lit,dist;if(!trees(&b,&lit,&dist,type))return 0;
            for(;;){
                int s=symbol(&b,&lit);if(s<0)return 0;
                if(s<256){if(pos>=outsize)return 0;out[pos++]=(B)s;continue;}
                if(s==256)break;
                if(s>285)return 0;
                int length=lengthBase[s-257]+(int)take(&b,lengthExtra[s-257]);
                int d=symbol(&b,&dist);if(d<0||d>=30)return 0;
                unsigned distance=distBase[d]+take(&b,d<4?0:(d-2)/2);
                if(b.bad||distance>pos||(size_t)length>outsize-pos)return 0;
                while(length--){out[pos]=out[pos-distance];pos++;}
            }
        }
        if(b.bad)return 0;
    }while(!final);
    return pos==outsize;
}
static D crc32_bytes(const B*data,int n){
    D table[256];
    {for(D i=0;i<256;i++){D c=i;for(int j=0;j<8;j++)c=(c>>1)^((0u-(c&1u))&0xedb88320u);table[i]=c;}}
    D c=0xffffffff;for(int i=0;i<n;i++)c=table[(c^data[i])&255]^(c>>8);
    return ~c;
}
Bytes read_bytes(const W*path,int limit){
    Bytes b={0};H f=CreateFileW(path,0x80000000u,7,0,3,0x80,0);if(f==(H)-1)return b;
    int64_t size;D got=0;
    if(GetFileSizeEx(f,&size)&&size>=0&&size<=limit){
        b.bytes=malloc((size_t)size+2);
        if(b.bytes&&ReadFile(f,b.bytes,(D)size,&got,0)&&got==(D)size){b.size=(int)size;b.bytes[size]=b.bytes[size+1]=0;}
        else{free(b.bytes);b.bytes=0;}
    }
    CloseHandle(f);return b;
}
static void close_zip(Archive*z){
    if(!z)return;
    for(int i=0;i<z->count;i++)free(z->entries[i].name);
    free(z->entries);free(z->file.bytes);free(z);
}
static Archive *read_zip(Bytes data){
    Archive*z=calloc(1,sizeof(*z));if(!z){free(data.bytes);return 0;}z->file=data;
    const B*p=data.bytes;int size=data.size,end=size-22;
    for(;end>=imax(0,size-65557);end--)if(u32(p+end)==0x06054b50&&end+22+(int)u16(p+end+20)==size)break;
    if(end<imax(0,size-65557)||u16(p+end+4)||u16(p+end+6))goto bad;
    int n=(int)u16(p+end+10);D offset=u32(p+end+16);
    if(!n||n>40000||!inside(offset,u32(p+end+12),(size_t)end))goto bad;
    z->entries=calloc((size_t)n,sizeof(Entry));if(!z->entries)goto bad;
    for(int i=0;i<n;i++){
        if(!inside(offset,46,(size_t)end)||u32(p+offset)!=0x02014b50)goto bad;
        const B*c=p+offset;int name=(int)u16(c+28),more=(int)u16(c+30)+(int)u16(c+32);
        if(!name||name>4095||!inside(offset+46,(size_t)name+more,(size_t)end))goto bad;
        Entry*e=&z->entries[z->count++];e->name=malloc((size_t)name+1);if(!e->name)goto bad;
        memcpy(e->name,c+46,(size_t)name);e->name[name]=0;e->crc=u32(c+16);e->flags=u16(c+8);e->method=u16(c+10);
        e->compressed=u32(c+20);e->plain=u32(c+24);e->offset=u32(c+42);offset+=(D)(46+name+more);
    }
    return z;
bad:close_zip(z);return 0;
}
Bytes unzip_at(Archive*z,int index){
    Bytes b={0};if(!z||index<0||index>=z->count)return b;
    Entry*e=&z->entries[index];size_t off=e->offset,size=(size_t)z->file.size;const B*p=z->file.bytes;
    if(!inside(off,30,size)||u32(p+off)!=0x04034b50||(e->flags&1)||e->plain>MAX_ENTRY)return b;
    off+=(size_t)30+u16(p+off+26)+u16(p+off+28);
    if(!inside(off,e->compressed,size)||(e->method!=8&&e->method!=0))return b;
    b.bytes=malloc((size_t)e->plain+2);if(!b.bytes)return b;
    if(!e->method){if(e->compressed!=e->plain)goto bad;memcpy(b.bytes,p+off,e->plain);}
    else if(!inflate_raw(p+off,e->compressed,b.bytes,e->plain))goto bad;
    if(crc32_bytes(b.bytes,(int)e->plain)!=e->crc)goto bad;
    b.bytes[e->plain]=b.bytes[e->plain+1]=0;b.size=(int)e->plain;return b;
bad:free(b.bytes);b.bytes=0;return b;
}
static int entry_for(Archive*z,const char*name){
    if(!name)return -1;
    for(int i=0;i<z->count;i++)if(!strcmp(z->entries[i].name,name))return i;
    return -1;
}
void add_chars(WideBuf*b,const W*s,int n){
    if(n<=0||!s||b->failed)return;
    if(n>MAX_TOTAL_TEXT-b->n){b->failed=1;return;}
    int need=b->n+n+1;
    if(need>b->cap){
        int cap=imax(need,b->cap?b->cap*2:128);W*next=realloc(b->s,(size_t)cap*sizeof(W));if(!next){b->failed=1;return;}b->s=next;b->cap=cap;
    }
    memcpy(b->s+b->n,s,(size_t)n*sizeof(W));b->n+=n;b->s[b->n]=0;
}
void add_text(WideBuf*b,const W*s){if(s)add_chars(b,s,(int)wcslen(s));}
W *finish_text(WideBuf*b){if(b->failed){free(b->s);memset(b,0,sizeof(*b));return 0;}W*s=b->s?b->s:calloc(1,sizeof(W));memset(b,0,sizeof(*b));return s;}
W *dupw(const W*s){WideBuf b={0};add_text(&b,s);return finish_text(&b);}
static W*unicode_text(Bytes data){
    const B*p=data.bytes;int n=data.size;if(!p)return 0;
    int be=n>=2&&p[0]==0xfe&&p[1]==0xff,le=n>=2&&p[0]==0xff&&p[1]==0xfe;
    int bom=le||be;
    if(!bom&&n>=4){le=!p[1]&&!p[3]&&p[0]&&p[2];be=!p[0]&&!p[2]&&p[1]&&p[3];}
    if(le||be){int off=bom?2:0,k=(n-off)/2;W*s=malloc(((size_t)k+1)*2);if(!s)return 0;for(int i=0;i<k;i++){int j=off+2*i;s[i]=(W)(le?u16(p+j):(p[j]<<8)|p[j+1]);if(!s[i])s[i]=0xfffd;}s[k]=0;return s;}
    if(n>=3&&p[0]==0xef&&p[1]==0xbb&&p[2]==0xbf){p+=3;n-=3;}
    if(!n)return dupw(L"");
    int cp=65001,k=MultiByteToWideChar(cp,8,(const char*)p,n,0,0);
    if(k<=0){cp=0;k=MultiByteToWideChar(cp,0,(const char*)p,n,0,0);}if(k<=0)return 0;
    W*s=malloc(((size_t)k+1)*2);if(!s)return 0;MultiByteToWideChar(cp,0,(const char*)p,n,s,k);
    for(int i=0;i<k;i++)if(!s[i])s[i]=0xfffd;
    s[k]=0;return s;
}
static W*entry_text(Archive*z,int index){Bytes b=unzip_at(z,index);W*s=unicode_text(b);free(b.bytes);return s;}
static int space(W c){return c==32||c==9||c==10||c==13||c==12||c==0xa0;}
static W lower(W c){return c>=L'A'&&c<=L'Z'?(W)(c+32):c;}
static int same(const W*s,int n,const W*key){int i=0;for(;i<n&&key[i];i++)if(lower(s[i])!=lower(key[i]))return 0;return i==n&&!key[i];}
static int hex(W c){return c>=48&&c<=57?c-48:lower(c)>=97&&lower(c)<=102?lower(c)-87:-1;}
static unsigned entity(const W*s,int n){
    if(n<1)return 0;
    if(s[0]==L'#'){int base=10,i=1;unsigned v=0;if(i<n&&lower(s[i])=='x'){base=16;i++;}if(i==n)return 0;
        for(;i<n;i++){int k=hex(s[i]);if(k<0||k>=base||v>0x10ffffu/(unsigned)base)return 0;v=v*(unsigned)base+(unsigned)k;}return v&&v<=0x10ffff&&!(v>=0xd800&&v<=0xdfff)?v:0xfffd;}
    static const struct {const W*key;W v;} names[]={{L"amp",'&'},{L"lt",'<'},{L"gt",'>'},{L"quot",'"'},{L"apos",39},{L"nbsp",160},{L"mdash",0x2014},{L"ndash",0x2013},{L"lsquo",0x2018},{L"rsquo",0x2019},{L"ldquo",0x201c},{L"rdquo",0x201d},{L"hellip",0x2026},{L"copy",0xa9},{L"trade",0x2122},{L"bull",0x2022},{L"thinsp",0x2009},{L"shy",0xad}};
    for(int i=0;i<countof(names);i++)if(same(s,n,names[i].key))return names[i].v;
    return 0;
}
static void decode(WideBuf*b,const W*s,int n,int collapse){
    for(int i=0;i<n;i++){
        unsigned c=s[i];if(c=='&'){int j=i+1;while(j<n&&j-i<=16&&s[j]!=';'&&!space(s[j]))j++;
            if(j<n&&s[j]==';'){unsigned v=entity(s+i+1,j-i-1);if(v){c=v;i=j;}}}
        if(collapse&&space((W)c)){if(b->n&&!space(b->s[b->n-1]))add_text(b,L" ");continue;}
        if(c>65535){c-=65536;W pair[2]={(W)(0xd800+(c>>10)),(W)(0xdc00+(c&1023))};add_chars(b,pair,2);}
        else{W one=(W)c;add_chars(b,&one,1);}
    }
}
typedef struct {const W*name,*attrs,*end,*text;int nameLen,textLen,close,self;} Tag;
static int next_tag(const W**pos,Tag*t){
    const W*p=*pos;memset(t,0,sizeof(*t));if(!*p)return 0;
    if(*p!='<'){t->text=p;while(*p&&*p!='<')p++;t->textLen=(int)(p-t->text);*pos=p;return 1;}
    if(!wcsncmp(p,L"<!--",4)){p+=4;while(*p&&wcsncmp(p,L"-->",3))p++;*pos=*p?p+3:p;return 1;}
    if(!wcsncmp(p,L"<![CDATA[",9)){p+=9;t->text=p;while(*p&&wcsncmp(p,L"]]>",3))p++;t->textLen=(int)(p-t->text);*pos=*p?p+3:p;return 1;}
    p++;if(*p=='/'){t->close=1;p++;}while(space(*p))p++;
    const W*name=p;while(*p&&!space(*p)&&*p!='>'&&*p!='/'){if(*p==':')name=p+1;p++;}
    t->name=name;t->nameLen=(int)(p-name);t->attrs=p;W quote=0;
    while(*p){if(quote){if(*p==quote)quote=0;}else if(*p==39||*p=='"')quote=*p;else if(*p=='>')break;p++;}
    t->end=p;t->self=p>t->attrs&&p[-1]=='/';*pos=*p?p+1:p;return 1;
}
static int tagis(Tag*t,const W*key){return t->name&&same(t->name,t->nameLen,key);}
static W*attr(Tag*t,const W*key){
    const W*p=t->attrs;
    while(p&&p<t->end){while(p<t->end&&(space(*p)||*p=='/'))p++;if(p==t->end)break;
        const W*n=p;while(p<t->end&&!space(*p)&&*p!='='&&*p!='/'){if(*p==':')n=p+1;p++;}
        int len=(int)(p-n);while(p<t->end&&space(*p))p++;if(p==t->end||*p!='='){if(!len&&p<t->end)p++;continue;}
        p++;while(p<t->end&&space(*p))p++;W q=p<t->end&&(*p==39||*p=='"')?*p++:0;
        const W*v=p;while(p<t->end&&(q?*p!=q:!space(*p)&&*p!='/'))p++;
        if(same(n,len,key)){WideBuf b={0};decode(&b,v,(int)(p-v),0);return finish_text(&b);}if(q&&p<t->end)p++;
    }return 0;
}
static int resolve_entry(Archive*z,int base,const W*ref){
    if(!ref||!*ref)return -1;
    int units=(int)wcslen(ref);if(units>4095)return -1;
    /* The EPUB parser runs on the UI thread. Keep the large path buffers off its stack. */
    char *path=z->path,*encoded=z->encoded;int prefix=0;
    if(base>=0&&ref[0]!='/'){const char*name=z->entries[base].name;for(int i=0;name[i];i++)if(name[i]=='/')prefix=i+1;if(prefix>=4095)return -1;memcpy(path,name,(size_t)prefix);}
    int n=0;while(n<units&&ref[n]!='#'&&ref[n]!='?')n++;
    if(!n)return base;
    int byteLen=WideCharToMultiByte(65001,0,ref,n,encoded,4095,0,0);if(byteLen<=0)return -1;
    int used=prefix,segment=prefix;
    for(int i=0;i<=byteLen;i++){
        unsigned c=i==byteLen?'/':(B)encoded[i];
        if(c=='%'&&i+2<byteLen){int a=hex((B)encoded[i+1]),b=hex((B)encoded[i+2]);if(a>=0&&b>=0){c=(unsigned)(a*16+b);i+=2;}}
        if(!c||c==':'||c=='\\')return -1;
        if(c=='/'){int len=used-segment;if(!len||(len==1&&path[segment]=='.')){used=segment;continue;}
            if(len==2&&path[segment]=='.'&&path[segment+1]=='.'){if(!segment)return -1;used=segment-1;while(used&&path[used-1]!='/')used--;segment=used;continue;}
            if(used>=4095)return -1;
            path[used++]='/';segment=used;
        }else{if(used>=4094)return -1;path[used++]=(char)c;}
    }
    if(used&&path[used-1]=='/')used--;
    path[used]=0;return entry_for(z,path);
}
static int leaf(Book*b,W*text,const W*title,int image){
    if(!text||b->count>=150000){free(text);return 0;}
    if(b->count==b->cap){int cap=b->cap?b->cap*2:16;Leaf*items=realloc(b->items,(size_t)cap*sizeof(*items));if(!items){free(text);return 0;}b->items=items;b->cap=cap;}
    b->items[b->count++]=(Leaf){text,dupw(title?title:L""),image};return 1;
}
static int paginate(Book*b,const W*s,const W*title){
    if(!s)return 0;int n=(int)wcslen(s),i=0;
    while(i<n){while(i<n&&space(s[i]))i++;if(i==n)break;
        int end=imin(n,i+1150);
        if(end<n){int j=end;while(j>i+550&&s[j-1]!='\n')j--;if(j<=i+550){j=end;while(j>i+550&&!space(s[j]))j--;}
            if(j>i+550)end=j;else if(end>i&&s[end-1]>=0xd800&&s[end-1]<=0xdbff)end--;}
        int trim=end;while(trim>i&&space(s[trim-1]))trim--;
        WideBuf buf={0};add_chars(&buf,s+i,trim-i);if(!leaf(b,finish_text(&buf),title,-1))return 0;i=end;
    }return 1;
}
static void newline(WideBuf*b){
    while(b->n&&b->s[b->n-1]==' ')b->n--;
    if(b->s)b->s[b->n]=0;
    if(b->n&&b->s[b->n-1]!='\n')add_text(b,L"\r\n\r\n");
}
static int flush_run(Book*b,WideBuf*body,const W*title){
    if(body->failed)return 0;
    int ok=paginate(b,body->s?body->s:L"",title);free(body->s);memset(body,0,sizeof(*body));return ok;
}
static int chapter(Book*b,int located,const W*html){
    const W*p=html;Tag t;WideBuf body={0},heading={0};int head=0,skip=0,inHeading=0;
    int hasBody=0,insideBody=0;
    for(const W*probe=html;next_tag(&probe,&t);)if(tagis(&t,L"body")&&!t.close){hasBody=1;break;}
    while(next_tag(&p,&t)){
        if(tagis(&t,L"body")){insideBody=!t.close;continue;}
        if(tagis(&t,L"head")){head=!t.close;continue;}
        if(tagis(&t,L"script")||tagis(&t,L"style")||tagis(&t,L"noscript")){if(!t.self)skip=imax(0,skip+(t.close?-1:1));continue;}
        if(head||skip||(hasBody&&!insideBody))continue;
        if(t.text){decode(&body,t.text,t.textLen,1);if(inHeading&&heading.n<120)decode(&heading,t.text,imin(t.textLen,120-heading.n),1);continue;}
        int h=t.nameLen==2&&lower(t.name[0])=='h'&&t.name[1]>='1'&&t.name[1]<='6';
        if(h){if(t.close)inHeading=0;else if(!heading.n)inHeading=1;}
        if(h||tagis(&t,L"p")||tagis(&t,L"div")||tagis(&t,L"br")||tagis(&t,L"li")||tagis(&t,L"blockquote")||tagis(&t,L"tr"))newline(&body);
        if(!t.close&&(tagis(&t,L"img")||tagis(&t,L"image"))){
            W*href=attr(&t,tagis(&t,L"img")?L"src":L"href"),*alt=attr(&t,L"alt");int img=resolve_entry(b->zip,located,href);free(href);
            if(img>=0){if(!flush_run(b,&body,heading.s)||!leaf(b,alt?alt:dupw(L""),heading.s,img)){free(body.s);free(heading.s);return 0;}}
            else{add_text(&body,alt);free(alt);}
        }
    }
    int ok=flush_run(b,&body,heading.s);free(heading.s);return ok;
}
typedef struct {W*id;int file;} Item;
static int package_index(Archive *z){
    int ctr=entry_for(z,"META-INF/container.xml");W*c=entry_text(z,ctr);if(!c)return -1;
    const W*p=c;Tag t;int package=-1;
    while(next_tag(&p,&t))if(!t.close&&tagis(&t,L"rootfile")){W*ref=attr(&t,L"full-path");package=resolve_entry(z,-1,ref);free(ref);if(package>=0)break;}
    free(c);return package;
}
static int has_cover_property(const W *value){
    while(value&&*value){
        while(space(*value))value++;
        const W *start=value;
        while(*value&&!space(*value))value++;
        if(same(start,(int)(value-start),L"cover-image"))return 1;
    }
    return 0;
}
int epub_cover(const W *path,Picture *out){
    Archive *z=read_zip(read_bytes(path,MAX_FILE));
    if(!z)return 0;
    int package=package_index(z),image=-1;
    W *opf=entry_text(z,package),*coverId=0;
    Tag tag;
    const W *cursor=opf;
    while(cursor&&next_tag(&cursor,&tag)){
        if(tag.close||!tagis(&tag,L"meta"))continue;
        W *name=attr(&tag,L"name");
        int cover=name&&!_wcsicmp(name,L"cover");free(name);
        if(cover){coverId=attr(&tag,L"content");break;}
    }
    cursor=opf;
    while(cursor&&next_tag(&cursor,&tag)){
        if(tag.close||!tagis(&tag,L"item"))continue;
        W *properties=attr(&tag,L"properties"),*id=attr(&tag,L"id");
        int cover=has_cover_property(properties)||(id&&coverId&&!_wcsicmp(id,coverId));
        free(properties);free(id);
        if(cover){
            W *href=attr(&tag,L"href");image=resolve_entry(z,package,href);free(href);
            if(image>=0)break;
        }
    }
    Bytes bytes=unzip_at(z,image);
    int ok=decode_picture(bytes.bytes,bytes.size,out);
    free(bytes.bytes);free(opf);free(coverId);close_zip(z);return ok;
}
static int parse_epub(Book*b,W**err){
    Archive*z=b->zip;
    int package=package_index(z);
    W*opf=entry_text(z,package);if(!opf)return 0;
    const W *p;Tag t;
    Item*items=calloc((size_t)z->count,sizeof(Item));int count=0,ok=1;size_t expanded=0;int missed=0;
    if(!items){free(opf);return 0;}
    p=opf;while(next_tag(&p,&t))if(!t.close&&tagis(&t,L"item")&&count<z->count){W*id=attr(&t,L"id"),*href=attr(&t,L"href");int idx=resolve_entry(z,package,href);free(href);
        if(id&&idx>=0)items[count++]=(Item){id,idx};else free(id);}
    p=opf;while(ok&&next_tag(&p,&t)){if(t.close||!tagis(&t,L"itemref"))continue;
        W*linear=attr(&t,L"linear");int optional=linear&&!_wcsicmp(linear,L"no");free(linear);if(optional)continue;
        W*id=attr(&t,L"idref");if(!id)continue;int idx=-1;for(int j=0;j<count;j++)if(!wcsncmp(id,items[j].id,wcslen(id)+1)){idx=items[j].file;break;}free(id);
        if(idx<0){missed++;continue;}
        expanded+=z->entries[idx].plain;if(expanded>MAX_TOTAL_TEXT){*err=dupw(L"This EPUB is too large to lay out in memory.");ok=0;break;}
        const char*nm=z->entries[idx].name;int len=(int)strlen(nm);
        if((len>4&&(!_stricmp(nm+len-4,".png")||!_stricmp(nm+len-4,".jpg")||!_stricmp(nm+len-4,".gif")))||(len>5&&!_stricmp(nm+len-5,".jpeg"))){ok=leaf(b,dupw(L""),L"",idx);continue;}
        W*html=entry_text(z,idx);if(!html){missed++;continue;}
        int first=b->count;ok=chapter(b,idx,html);free(html);
        if(ok&&first<b->count&&(!b->items[first].title||!*b->items[first].title)){
            W label[48];_snwprintf(label,47,L"Section %d",first+1);
            for(int k=first;k<b->count&&(!b->items[k].title||!*b->items[k].title);k++){
                free(b->items[k].title);b->items[k].title=dupw(label);
            }
        }
    }
    if(missed){*err=dupw(L"One or more chapters could not be read. Choose an unencrypted EPUB with all chapters included.");ok=0;}
    for(int j=0;j<count;j++)free(items[j].id);free(items);free(opf);return ok&&b->count;
}
int open_text_book(const W*path,int epub,Book*b,W**err){
    *err=0;memset(b,0,sizeof(*b));Bytes data=read_bytes(path,epub?MAX_FILE:MAX_TOTAL_TEXT);
    if(!data.bytes){*err=dupw(L"The book could not be read. Check the file and its size.");return 0;}
    int ok=0;
    if(epub){b->zip=read_zip(data);if(b->zip)ok=parse_epub(b,err);}
    else{W*raw=unicode_text(data);free(data.bytes);if(raw){WideBuf norm={0};for(const W*p=raw;*p;p++){if(*p=='\r'){if(p[1]=='\n')p++;add_text(&norm,L"\r\n");}else if(*p=='\n')add_text(&norm,L"\r\n");else add_chars(&norm,p,1);}free(raw);W*s=finish_text(&norm);if(s)ok=paginate(b,s,L"");free(s);if(ok&&!b->count)ok=leaf(b,dupw(L""),L"",-1);}}
    if(!ok){if(!*err)*err=dupw(epub?L"This EPUB could not be read. Choose a DRM-free EPUB file.":L"This text file could not be read.");free_book(b);}
    return ok;
}
void free_book(Book*b){for(int i=0;i<b->count;i++){free(b->items[i].text);free(b->items[i].title);}free(b->items);close_zip(b->zip);memset(b,0,sizeof(*b));}

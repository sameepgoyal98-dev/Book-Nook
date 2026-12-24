#include "share.h"

/* Use the Windows clipboard for both rendered pages and text. The browser
   receives an ordinary paste only after its active ChatGPT editor has focus. */
static volatile unsigned generation;
void cancel_paste(void){__atomic_add_fetch(&generation,1,__ATOMIC_SEQ_CST);}
static H clipboard_block(const W*text,const Picture*image,D*format){
    int bitmap=image&&image->pixels;
    size_t stride=bitmap?((size_t)image->w*3+3)&~(size_t)3:0;
    size_t bytes=bitmap?stride*image->h:(wcslen(text)+1)*sizeof(W);
    H data=GlobalAlloc(2,bytes+(bitmap?sizeof(DibHead):0));if(!data)return 0;
    B*p=GlobalLock(data);if(!p){GlobalFree(data);return 0;}
    if(bitmap){
        DibHead info={sizeof(info),image->w,image->h,1,24,0,(D)bytes,0,0,0,0};
        memcpy(p,&info,sizeof(info));p+=sizeof(info);
        for(int y=image->h-1;y>=0;y--){
            const B*source=(const B*)(image->pixels+(size_t)y*image->w);
            memset(p,0,stride);
            for(int x=0;x<image->w;x++)memcpy(p+(size_t)x*3,source+(size_t)x*4,3);
            p+=stride;
        }
        *format=8;
    }else{memcpy(p,text,bytes);*format=13;}
    GlobalUnlock(data);return data;
}
typedef struct {unsigned short type,reserved[3];union{W*str;int number;B storage[16];}value;} Variant;
typedef struct {void**v;} AutomationObject;
#define FN(o,n,T) ((T)((AutomationObject*)o)->v[n])
static void drop(H o){if(o)FN(o,2,D(*)(H))(o);}
static HR prop(H e,int key,Variant*v){memset(v,0,sizeof(*v));return FN(e,10,HR(*)(H,int,Variant*))(e,key,v);}
static int number(H e,int key){Variant v={0};prop(e,key,&v);int result=v.type==3?v.value.number:0;VariantClear(&v);return result;}
static int string_matches(H e,int key,const W*expected,int origin){
    Variant v={0};prop(e,key,&v);int match=0;
    if(v.type==8&&v.value.str){
        const W*s=v.value.str;
        if(origin){size_t n=wcslen(expected);match=!wcsncmp(s,expected,n)&&(s[n]==0||s[n]=='/'||s[n]=='?'||s[n]=='#');}
        else match=!_wcsicmp(s,expected);
    }
    VariantClear(&v);return match;
}
/* Accept a ChatGPT project or a private conversation URL. */
W *chat_link(const W*url){
    if(!url)return 0;
    while(*url==' ')url++;
    const W*host=L"https://chatgpt.com/";
    size_t prefix=wcslen(host);
    if(wcsncmp(url,host,prefix))return 0;
    const W*path=url+prefix;
    int project=path[0]=='g'&&path[1]=='/';
    if(project){
        path+=2;
        if(wcsncmp(path,L"g-p-",4))return 0;
        while(*path&&*path!='/'){
            if(!((*path>='a'&&*path<='z')||(*path>='A'&&*path<='Z')||(*path>='0'&&*path<='9')||*path=='-'))return 0;
            path++;
        }
        if(*path!='/')return 0;
        path++;
    }
    const W*end;
    if(project&&!wcsncmp(path,L"project",7))end=path+7;
    else{
        if(wcsncmp(path,L"c/",2))return 0;
        const W*id=path+2;end=id;
        while((*end>='a'&&*end<='z')||(*end>='A'&&*end<='Z')||(*end>='0'&&*end<='9')||*end=='-')end++;
        if(end-id<8||end-id>128)return 0;
    }
    if(end-url>1000)return 0;
    const W*tail=end;if(*tail=='/')tail++;while(*tail==' ')tail++;
    if(*tail&&*tail!='?'&&*tail!='#')return 0;
    WideBuf b={0};add_chars(&b,url,(int)(end-url));return finish_text(&b);
}
static int document_matches(H node,int key,const W*target){
    if(!target||!*target||!_wcsicmp(target,L"https://chatgpt.com/"))return string_matches(node,key,L"https://chatgpt.com",1);
    Variant v={0};prop(node,key,&v);int same=0;
    if(v.type==8&&v.value.str){
        W*actual=chat_link(v.value.str);
        if(actual){
            const W*a=wcsrchr(actual,'/'),*b=wcsrchr(target,'/');
            if(a&&b){
                if(!_wcsicmp(b,L"/project"))same=!_wcsicmp(actual,target);
                else same=!_wcsicmp(a,b);
            }
            free(actual);
        }
    }
    VariantClear(&v);return same;
}
static int verified_editor(H walker,H edit,const W*target){
    if(!edit)return 0;
    if(!(string_matches(edit,30011,L"prompt-textarea",0)||
        (number(edit,30003)==50004&&(string_matches(edit,30005,L"Ask anything",0)||string_matches(edit,30005,L"Message ChatGPT",0)))))return 0;
    H node=edit;
    int safe=0;
    for(int depth=0;depth<24&&!safe;depth++){
        H parent=0;HR hr=FN(walker,3,HR(*)(H,H,H*))(walker,node,&parent);
        if(node!=edit)drop(node);
        node=parent;if(hr<0||!node)break;
        if(number(node,30003)==50030){
            safe=document_matches(node,30045,target)||document_matches(node,30092,target);
            break;
        }
    }
    if(node&&node!=edit)drop(node);
    return safe;
}
typedef struct {D type,pad;unsigned short key,scan;D flags,time,pad2;U extra;B rest[8];} KeyInput;
STATIC_ASSERT(sizeof(KeyInput)==40);
typedef struct {unsigned gen,clipboard;H reader;uint64_t deadline;W*target;} PasteJob;
static D paste_worker(H arg){
    PasteJob job=*(PasteJob*)arg;free(arg);
    const Guid cls={0xff48dba4,0x60ef,0x4201,{0xaa,0x87,0x54,0x10,0x3e,0xef,0x59,0x4e}};
    const Guid iid={0x30cbe57d,0xd9d0,0x452a,{0xab,0x13,0x7a,0xc5,0xac,0x48,0x25,0xee}};
    if(CoInitializeEx(0,0)<0){free(job.target);return 0;}
    H uia=0,walker=0,composer=0;int pasted=0;
    if(CoCreateInstance(&cls,0,1,&iid,&uia)>=0){
        FN(uia,16,HR(*)(H,H*))(uia,&walker);
        Variant id={0};id.type=8;id.value.str=SysAllocString(L"prompt-textarea");
        if(id.value.str)FN(uia,23,HR(*)(H,int,Variant,H*))(uia,30011,id,&composer);
        VariantClear(&id);
    }
    while(walker&&GetTickCount64()<job.deadline&&GetClipboardSequenceNumber()==job.clipboard&&__atomic_load_n(&generation,__ATOMIC_SEQ_CST)==job.gen){
        Sleep(120);H front=GetForegroundWindow();if(!front||front==job.reader)continue;
        H edit=0;
        FN(uia,8,HR(*)(H,H*))(uia,&edit);
        int safe=verified_editor(walker,edit,job.target);
        if(!safe&&composer){
            drop(edit);edit=0;
            H browser=0;
            if(FN(uia,6,HR(*)(H,H,H*))(uia,front,&browser)>=0&&browser)
                FN(browser,5,HR(*)(H,int,H,H*))(browser,4,composer,&edit);
            drop(browser);
            safe=verified_editor(walker,edit,job.target);
            if(safe&&GetForegroundWindow()==front&&GetClipboardSequenceNumber()==job.clipboard&&
                __atomic_load_n(&generation,__ATOMIC_SEQ_CST)==job.gen)
                safe=FN(edit,3,HR(*)(H))(edit)>=0;
        }
        if(safe){
            H again=0;int same=0;
            if(FN(uia,8,HR(*)(H,H*))(uia,&again)>=0&&again)FN(uia,3,HR(*)(H,H,H,int*))(uia,edit,again,&same);drop(again);
            if(same&&GetForegroundWindow()==front&&GetClipboardSequenceNumber()==job.clipboard&&
                GetTickCount64()<job.deadline&&__atomic_load_n(&generation,__ATOMIC_SEQ_CST)==job.gen&&GetKeyState(0x11)>=0&&GetKeyState(0x12)>=0&&GetKeyState(0x10)>=0){
                KeyInput keys[4]={{.type=1,.key=0x11},{.type=1,.key='V'},{.type=1,.key='V',.flags=2},{.type=1,.key=0x11,.flags=2}};
                pasted=SendInput(4,keys,sizeof(KeyInput))==4;drop(edit);break;
            }
        }drop(edit);
    }
    if(__atomic_load_n(&generation,__ATOMIC_SEQ_CST)==job.gen)
        PostMessageW(job.reader,SHARE_RESULT,pasted,GetClipboardSequenceNumber()==job.clipboard);
    drop(composer);drop(walker);drop(uia);free(job.target);CoUninitialize();return 0;
}
int share_page(H owner,const W*text,const Picture*image,const W*chat){
    cancel_paste();
    if((!image||!image->pixels)&&(!text||!*text))return 0;
    D format=0;H data=clipboard_block(text,image,&format);if(!data)return 0;
    if(!OpenClipboard(owner)){GlobalFree(data);return 0;}
    int ok=EmptyClipboard()&&SetClipboardData(format,data);CloseClipboard();
    if(!ok){GlobalFree(data);return 0;}
    if(!chat)return 1;
    unsigned seq=GetClipboardSequenceNumber();
    if((I)ShellExecuteW(owner,L"open",chat&&*chat?chat:L"https://chatgpt.com/",0,0,1)<=32)return 1;
    PasteJob*j=malloc(sizeof(*j));
    if(j){*j=(PasteJob){__atomic_load_n(&generation,__ATOMIC_SEQ_CST),seq,owner,GetTickCount64()+18000,dupw(chat?chat:L"")};
        if(!j->target){free(j);return 1;}
        H thread=CreateThread(0,0,paste_worker,j,0,0);if(thread){CloseHandle(thread);return 2;}free(j->target);free(j);}
    return 1;
}
W *clipboard_word(H owner){
    W*out=0;if(!OpenClipboard(owner))return 0;
    H d=GetClipboardData(13);
    if(d){const W*s=GlobalLock(d);if(s){size_t limit=GlobalSize(d)/2,n=0;
        while(n<limit&&n<=100&&s[n]&&s[n]!='\r'&&s[n]!='\n')n++;
        if(n&&n<=100&&n<limit&&!s[n])out=dupw(s);GlobalUnlock(d);}}
    CloseClipboard();return out;
}
int google_meaning(H owner,const W*word){
    if(!word)return 0;while(*word&&*word<=32)word++;int n=(int)wcslen(word);
    while(n&&word[n-1]<=32)n--;if(n<1||n>100)return 0;
    char bytes[400];int k=WideCharToMultiByte(65001,0,word,n,bytes,sizeof(bytes),0,0);
    if(k<=0)return 0;
    const W*hex=L"0123456789ABCDEF";WideBuf url={0};add_text(&url,L"https://www.google.com/search?q=define%20");
    for(int i=0;i<k;i++){unsigned v=(B)bytes[i];W part[3]={'%',hex[v>>4],hex[v&15]};add_chars(&url,part,3);}
    W*address=finish_text(&url);if(!address)return 0;int ok=(I)ShellExecuteW(owner,L"open",address,0,0,1)>32;free(address);return ok;
}

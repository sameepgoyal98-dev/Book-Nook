#include "reader.h"
/* The Windows SDK interfaces used here are IAsyncInfo, IPdfDocumentStatics,
   IPdfDocument, IPdfPage, IPdfPageRenderOptions, IStream and IClosable. */
typedef struct Interface {void **method;} Interface;
#define METHOD(obj,n,signature) ((signature)((Interface*)(obj))->method[n])
static const Guid streamInterface={0x0000000c,0,0,{0xc0,0,0,0,0,0,0,0x46}};
static const Guid asyncInfo={0x00000036,0,0,{0xc0,0,0,0,0,0,0,0x46}};
static const Guid randomStream={0x905a0fe1,0xbc53,0x11df,{0x8c,0x49,0,0x1e,0x4f,0xc6,0x86,0xda}};
static const Guid pdfStatics={0x433a0b5f,0xc007,0x4788,{0x90,0xf2,8,0x14,0x3d,0x92,0x25,0x99}};
static const Guid renderOptions={0x3c98056f,0xb7cf,0x4c29,{0x9a,4,0x52,0xd9,2,0x67,0xf4,0x25}};
static const Guid closable={0x30d5a829,0x7fa4,0x4026,{0x83,0xbb,0xd7,0x5b,0xae,0x4e,0xa9,0x9e}};
static const HR badFile=(HR)0x80004005;
static H ui,signalEvent,worker;
static volatile int stopping;
static PdfJob *volatile latest;
static void release(H o){if(o)METHOD(o,2,D(*)(H))(o);}
static HR query(H o,const Guid*id,H*out){return METHOD(o,0,HR(*)(H,const Guid*,H*))(o,id,out);}
static void close_resource(H obj){H c=0;if(obj&&query(obj,&closable,&c)>=0){METHOD(c,6,HR(*)(H))(c);release(c);}release(obj);}
static HR make_class(const W*name,const Guid*id,H*out,int factory){
    H str=0,tmp=0;HR hr=WindowsCreateString(name,(D)wcslen(name),&str);if(hr<0)return hr;
    if(factory)hr=RoGetActivationFactory(str,id,out);
    else{hr=RoActivateInstance(str,&tmp);if(hr>=0)hr=query(tmp,id,out);release(tmp);}
    WindowsDeleteString(str);return hr;
}
static HR completed(H operation,H*value){
    H info=0;HR hr=query(operation,&asyncInfo,&info);if(hr<0)return hr;
    uint64_t started=GetTickCount64();
    for(;;){int status=0;hr=METHOD(info,7,HR(*)(H,int*))(info,&status);
        if(hr<0||status!=0)break;
        if(__atomic_load_n(&stopping,__ATOMIC_ACQUIRE)||GetTickCount64()-started>120000){
            METHOD(info,9,HR(*)(H))(info);release(info);return (HR)0x800704c7;
        }
        Sleep(8);
    }
    if(hr>=0)hr=value?METHOD(operation,8,HR(*)(H,H*))(operation,value):METHOD(operation,8,HR(*)(H))(operation);
    release(info);return hr;
}
static HR open_pdf_with_stream(const W*path,H*stream,H*doc,int buffered){
    H factory=0,op=0;HR hr=buffered?badFile:CreateRandomAccessStreamOnFile(path,0,&randomStream,stream);
    if(buffered){
        /* Some Windows setups deny the WinRT file broker even when Win32 can read the file. */
        Bytes bytes=read_bytes(path,384*1024*1024);
        H memory=bytes.size>0?SHCreateMemStream(bytes.bytes,(D)bytes.size):0;
        free(bytes.bytes);
        if(memory){
            hr=CreateRandomAccessStreamOverStream(memory,0,&randomStream,stream);
            release(memory);
        }
    }
    if(hr>=0)hr=make_class(L"Windows.Data.Pdf.PdfDocument",&pdfStatics,&factory,1);
    if(hr>=0)hr=METHOD(factory,8,HR(*)(H,H,H*))(factory,*stream,&op);
    if(hr>=0)hr=completed(op,doc);release(op);release(factory);return hr;
}
static HR open_pdf(const W*path,H*stream,H*doc){
    HR hr=open_pdf_with_stream(path,stream,doc,0);
    if(hr>=0||hr==(HR)0x8007052b||hr==(HR)0x80070056)return hr;
    release(*doc);close_resource(*stream);*doc=*stream=0;
    return open_pdf_with_stream(path,stream,doc,1);
}
void free_picture(Picture*p){free(p->pixels);memset(p,0,sizeof(*p));}
static int decode_stream(H stream,Picture*dst){
    H bmp=0;LockedBitmap lock={0};D w=0,h=0;int ok=0;
    if(GdipCreateBitmapFromStream(stream,&bmp)||!bmp)return 0;
    if(GdipGetImageWidth(bmp,&w)||GdipGetImageHeight(bmp,&h)||w==0||h==0||(uint64_t)w*h>22000000||w>24000||h>24000)goto done;
    int area[4]={0,0,(int)w,(int)h};
    if(GdipBitmapLockBits(bmp,area,1,0x26200a,&lock))goto done;
    dst->pixels=malloc((size_t)w*h*4);
    if(dst->pixels){
        dst->w=(int)w;dst->h=(int)h;
        for(D y=0;y<h;y++)memcpy(dst->pixels+(size_t)y*w,(const B*)lock.scan+(I)y*lock.stride,(size_t)w*4);
        ok=1;
    }
    GdipBitmapUnlockBits(bmp,&lock);
done:GdipDisposeImage(bmp);return ok;
}
int decode_picture(const B*bytes,int size,Picture*dst){
    if(!bytes||size<=0)return 0;H stream=SHCreateMemStream(bytes,(D)size);if(!stream)return 0;
    int ok=decode_stream(stream,dst);release(stream);return ok;
}
static HR draw_pdf(H doc,int pageIndex,int width,PdfResult*r){
    H page=0,memory=0,random=0,opts=0,op=0;D pages=0;
    HR hr=METHOD(doc,7,HR(*)(H,D*))(doc,&pages);if(hr<0||!pages)return hr<0?hr:badFile;
    r->count=(int)pages;r->page=clampi(pageIndex,0,r->count-1);
    hr=METHOD(doc,6,HR(*)(H,D,H*))(doc,(D)r->page,&page);if(hr<0)goto done;
    float dim[2]={0};hr=METHOD(page,10,HR(*)(H,float*))(page,dim);if(hr<0)goto done;
    if(!(dim[0]>0&&dim[1]>0)){hr=badFile;goto done;}
    float ratio=dim[1]/dim[0];width=clampi(width,120,2100);
    if(ratio>0&&(float)width*ratio>2800.0f)width=imax(1,(int)(2800.0f/ratio));
    hr=make_class(L"Windows.Storage.Streams.InMemoryRandomAccessStream",&randomStream,&random,0);
    if(hr<0)goto done;
    hr=make_class(L"Windows.Data.Pdf.PdfPageRenderOptions",&renderOptions,&opts,0);
    if(hr>=0)hr=METHOD(opts,9,HR(*)(H,D))(opts,(D)width);
    if(hr>=0)hr=METHOD(page,7,HR(*)(H,H,H,H*))(page,random,opts,&op);
    if(hr>=0)hr=completed(op,0);
    if(hr<0){
        release(op);op=0;close_resource(random);random=0;
        hr=make_class(L"Windows.Storage.Streams.InMemoryRandomAccessStream",&randomStream,&random,0);
        if(hr>=0)hr=METHOD(page,6,HR(*)(H,H,H*))(page,random,&op);
        if(hr>=0)hr=completed(op,0);
    }
    if(hr<0)goto done;
    hr=CreateStreamOverRandomAccessStream(random,&streamInterface,&memory);if(hr<0)goto done;
    hr=METHOD(memory,5,HR(*)(H,int64_t,D,uint64_t*))(memory,0,0,0);if(hr<0)goto done;
    if(!decode_stream(memory,&r->image))hr=badFile;
done:release(op);release(opts);release(random);release(memory);close_resource(page);return hr;
}
int pdf_cover(const W *path,Picture *out){
    H stream=0,doc=0;
    PdfResult result={0};
    HR hr=open_pdf(path,&stream,&doc);
    if(hr>=0)hr=draw_pdf(doc,0,200,&result);
    release(doc);close_resource(stream);
    *out=result.image;
    return hr>=0&&out->pixels;
}
static void free_job(PdfJob*j){if(j){free(j->path);free(j);}}
static D render_worker(H unused){
    (void)unused;
    HR init=RoInitialize(1);H doc=0,stream=0;W*path=0;
    for(;;){
        WaitForSingleObject(signalEvent,0xffffffff);if(__atomic_load_n(&stopping,__ATOMIC_ACQUIRE))break;
        PdfJob*j=__atomic_exchange_n(&latest,0,__ATOMIC_ACQ_REL);if(!j)continue;
        if(!j->path){release(doc);close_resource(stream);doc=stream=0;free(path);path=0;free_job(j);continue;}
        PdfResult*r=calloc(1,sizeof(*r));if(!r){free_job(j);continue;}r->seq=j->seq;r->error=init;
        if(init>=0){
            if(!doc||!path||_wcsicmp(path,j->path)){
                release(doc);close_resource(stream);doc=stream=0;free(path);path=dupw(j->path);
                r->error=open_pdf(j->path,&stream,&doc);
            }
            if(r->error>=0&&doc)r->error=draw_pdf(doc,j->page,j->wantWidth,r);
        }
        if(!PostMessageW(ui,PDF_DONE,0,(I)r)){free_picture(&r->image);free(r);}
        free_job(j);
    }
    release(doc);close_resource(stream);free(path);if(init>=0)RoUninitialize();return 0;
}
int pdf_start(H window){ui=window;signalEvent=CreateEventW(0,0,0,0);if(signalEvent)worker=CreateThread(0,0,render_worker,0,0,0);return worker!=0;}
void pdf_request(PdfJob*j){if(!worker){if(j&&j->path){PdfResult*r=calloc(1,sizeof(*r));if(r){r->seq=j->seq;r->error=badFile;PostMessageW(ui,PDF_DONE,0,(I)r);}}free_job(j);return;}free_job(__atomic_exchange_n(&latest,j,__ATOMIC_ACQ_REL));SetEvent(signalEvent);}
void pdf_stop(void){
    if(!worker)return;__atomic_store_n(&stopping,1,__ATOMIC_RELEASE);SetEvent(signalEvent);WaitForSingleObject(worker,0xffffffff);CloseHandle(worker);CloseHandle(signalEvent);
    free_job(__atomic_exchange_n(&latest,0,__ATOMIC_ACQ_REL));worker=0;
}

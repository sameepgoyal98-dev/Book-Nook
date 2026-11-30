#include "store.h"
static db_t *db;
static W *shelfDir;
static const char schema[]=
    "PRAGMA foreign_keys=ON;"
    "CREATE TABLE IF NOT EXISTS removed_books(id INTEGER PRIMARY KEY,kind INTEGER);"
    "CREATE TABLE IF NOT EXISTS reading_chat(id INTEGER PRIMARY KEY,url TEXT NOT NULL);"
    "CREATE TABLE IF NOT EXISTS highlights(id INTEGER PRIMARY KEY,book INTEGER,page INTEGER,type INTEGER,a INTEGER,b INTEGER,c INTEGER,d INTEGER);"
    "CREATE INDEX IF NOT EXISTS highlighted_page ON highlights(book,page,type);"
    "CREATE TABLE IF NOT EXISTS orientation(book INTEGER PRIMARY KEY,turn INTEGER);"
    "CREATE TABLE IF NOT EXISTS books("
    "id INTEGER PRIMARY KEY, original TEXT UNIQUE COLLATE NOCASE NOT NULL, title TEXT NOT NULL, kind INTEGER NOT NULL, "
    "page INTEGER DEFAULT 0, scroll INTEGER DEFAULT 0,zoom INTEGER DEFAULT 100,theme INTEGER DEFAULT 0,warmth INTEGER DEFAULT 1,"
    "touched INTEGER DEFAULT 0);"
    "CREATE TABLE IF NOT EXISTS marks(book INTEGER REFERENCES books(id),page INTEGER NOT NULL, PRIMARY KEY(book,page));";
static int sql(const char*statement){return db&&sqlite3_exec(db,statement,0,0,0)==0;}
static stmt_t *prepare(const char*s){stmt_t*q=0;if(db)sqlite3_prepare_v2(db,s,-1,&q,0);return q;}
static int done(stmt_t*q){if(!q)return 0;int rc=sqlite3_step(q);sqlite3_finalize(q);return rc==101;}
static void textparam(stmt_t*q,int ix,const W*s){sqlite3_bind_text16(q,ix,s?s:L"",-1,(H)(I)-1);}
static W *append_path(const W*a,const W*b){WideBuf w={0};add_text(&w,a);add_text(&w,L"\\");add_text(&w,b);return finish_text(&w);}
static W *shelf_copy(int id,int kind){W name[64];_snwprintf(name,63,L"%d.%ls",id,kind==K_PDF?L"pdf":kind==K_EPUB?L"epub":L"txt");return append_path(shelfDir,name);}
int store_open(void){
    W dir[272]={0};if(SHGetFolderPathW(0,0x1c,0,0,dir)<0)return 0;
    W*root=append_path(dir,L"Book Nook Reader");if(!root)return 0;CreateDirectoryW(root,0);
    W*database=append_path(root,L"reader.sqlite");shelfDir=append_path(root,L"Books");free(root);
    if(!database||!shelfDir){free(database);return 0;}CreateDirectoryW(shelfDir,0);
    int ok=sqlite3_open16(database,&db)==0;free(database);if(!ok)return 0;
    sqlite3_busy_timeout(db,3000);if(!sql(schema))return 0;clean_deleted_files();return 1;
}
void store_close(void){if(db){clean_deleted_files();sqlite3_close(db);}db=0;free(shelfDir);}
int import_book(const W*path,int kind,int*out){
    if(!sql("BEGIN IMMEDIATE"))return 0;
    stmt_t*q=prepare("SELECT id FROM books WHERE original=?");
    int id=0,added=0,ok=0;W*dest=0;W*tmp=0;
    if(!q)goto end;textparam(q,1,path);if(sqlite3_step(q)==100)id=sqlite3_column_int(q,0);sqlite3_finalize(q);
    if(!id){const W*title=wcsrchr(path,'\\');title=title?title+1:path;
        q=prepare("INSERT INTO books(id,original,title,kind) SELECT MAX(COALESCE((SELECT MAX(id) FROM books),0),COALESCE((SELECT MAX(id) FROM removed_books),0))+1,?,?,?");if(!q)goto end;
        textparam(q,1,path);textparam(q,2,title);sqlite3_bind_int(q,3,kind);if(!done(q))goto end;
        id=(int)sqlite3_last_insert_rowid(db);added=1;
    }
    dest=shelf_copy(id,kind);if(!dest)goto end;
    FileInfo oldInfo={0}, newInfo={0};
    int changed=!GetFileAttributesExW(dest,0,&oldInfo)||!GetFileAttributesExW(path,0,&newInfo)||
        oldInfo.low!=newInfo.low||oldInfo.high!=newInfo.high||oldInfo.written.low!=newInfo.written.low||oldInfo.written.high!=newInfo.written.high;
    if(added||changed){
        WideBuf w={0};add_text(&w,dest);add_text(&w,L".partial");tmp=finish_text(&w);
        if(!tmp||!CopyFileW(path,tmp,0)||!MoveFileExW(tmp,dest,9))goto end;
    }
    if(!sql("COMMIT"))goto end;
    *out=id;ok=1;
end:if(!ok){sql("ROLLBACK");if(tmp)DeleteFileW(tmp);if(added&&dest)DeleteFileW(dest);}free(tmp);free(dest);return ok;
}
static int apply_book_id(const char *statement,int id){
    stmt_t *query=prepare(statement);
    if(!query)return 0;
    sqlite3_bind_int(query,1,id);
    return done(query);
}
int delete_book(int id){
    if(id<=0||!sql("BEGIN IMMEDIATE"))return 0;
    /* Keep IDs reserved so a delayed cleanup cannot erase a newly imported book. */
    int ok=apply_book_id("INSERT INTO removed_books(id,kind) SELECT id,kind FROM books WHERE id=?",id)
        && apply_book_id("DELETE FROM highlights WHERE book=?",id)
        && apply_book_id("DELETE FROM marks WHERE book=?",id)
        && apply_book_id("DELETE FROM orientation WHERE book=?",id)
        && apply_book_id("DELETE FROM books WHERE id=?",id)
        && sql("COMMIT");
    if(!ok)sql("ROLLBACK");
    return ok;
}
void clean_deleted_files(void){
    if(!sql("BEGIN IMMEDIATE"))return;
    stmt_t *query=prepare("SELECT id,kind FROM removed_books WHERE kind IS NOT NULL AND id NOT IN (SELECT id FROM books) ORDER BY id");
    if(query){
        while(sqlite3_step(query)==100){
            int id=sqlite3_column_int(query,0);
            W *copy=shelf_copy(id,sqlite3_column_int(query,1));
            if(copy){
                D attrs=GetFileAttributesW(copy);
                if(attrs!=0xffffffff&&(attrs&1))SetFileAttributesW(copy,attrs&~1u);
                if(DeleteFileW(copy)||GetLastError()==2)
                    apply_book_id("UPDATE removed_books SET kind=NULL WHERE id=?",id);
                free(copy);
            }
        }
        sqlite3_finalize(query);
    }
    if(!sql("COMMIT"))sql("ROLLBACK");
}
void clear_record(Record*r){free(r->title);free(r->file);memset(r,0,sizeof(*r));}
int stored_book(int id,Record*r){
    memset(r,0,sizeof(*r));stmt_t*q=prepare("SELECT title,kind,page,scroll,zoom,theme,warmth FROM books WHERE id=?");
    if(!q)return 0;sqlite3_bind_int(q,1,id);
    if(sqlite3_step(q)!=100){sqlite3_finalize(q);return 0;}
    r->id=id;r->title=dupw(sqlite3_column_text16(q,0));r->kind=sqlite3_column_int(q,1);r->page=imax(0,sqlite3_column_int(q,2));r->scroll=imax(0,sqlite3_column_int(q,3));
    r->zoom=clampi(sqlite3_column_int(q,4),60,240);r->theme=clampi(sqlite3_column_int(q,5),0,2);r->warmth=clampi(sqlite3_column_int(q,6),0,4);
    r->file=shelf_copy(id,r->kind);
    sqlite3_finalize(q);return r->file&&r->title;
}
int last_book(void){stmt_t*q=prepare("SELECT id FROM books WHERE touched>0 ORDER BY touched DESC LIMIT 1");int id=0;if(q&&sqlite3_step(q)==100)id=sqlite3_column_int(q,0);if(q)sqlite3_finalize(q);return id;}
int save_position(Record*r){
    if(!r->id)return 1;
    stmt_t*q=prepare("UPDATE books SET page=?,scroll=?,zoom=?,theme=?,warmth=?,touched=(SELECT COALESCE(MAX(touched),0)+1 FROM books) WHERE id=?");
    if(!q)return 0;
    const int values[]={r->page,r->scroll,r->zoom,r->theme,r->warmth,r->id};
    for(int i=0;i<countof(values);i++)sqlite3_bind_int(q,i+1,values[i]);return done(q);
}
int mark_present(int id,int page){stmt_t*q=prepare("SELECT 1 FROM marks WHERE book=? AND page=?");if(!q)return 0;sqlite3_bind_int(q,1,id);sqlite3_bind_int(q,2,page);int yes=sqlite3_step(q)==100;sqlite3_finalize(q);return yes;}
int change_mark(int id,int page){stmt_t*q=prepare(mark_present(id,page)?"DELETE FROM marks WHERE book=? AND page=?":"INSERT INTO marks(book,page) VALUES(?,?)");
    if(!q)return 0;sqlite3_bind_int(q,1,id);sqlite3_bind_int(q,2,page);return done(q);}
int list_books(ListRow row,void*ctx){stmt_t*q=prepare("SELECT id,title FROM books WHERE touched>0 ORDER BY touched DESC,id DESC");if(!q)return 0;int n=0;
    while(sqlite3_step(q)==100){row(sqlite3_column_int(q,0),sqlite3_column_text16(q,1),ctx);n++;}sqlite3_finalize(q);return n;}
int list_marks(int id,ListRow row,void*ctx){stmt_t*q=prepare("SELECT page FROM marks WHERE book=? ORDER BY page");if(!q)return 0;int n=0;sqlite3_bind_int(q,1,id);
    while(sqlite3_step(q)==100){int p=sqlite3_column_int(q,0);W text[64];_snwprintf(text,63,L"Page %d",p+1);row(p,text,ctx);n++;}sqlite3_finalize(q);return n;}
int annotation(int book,int page,int type,int a,int b,int c,int d){
 stmt_t*q=prepare("INSERT INTO highlights(book,page,type,a,b,c,d) VALUES(?,?,?,?,?,?,?)");if(!q)return 0;
 int v[]={book,page,type,a,b,c,d};for(int i=0;i<7;i++)sqlite3_bind_int(q,i+1,v[i]);return done(q);
}
void each_annotation(int book,int page,int type,HighlightRow cb,void*ctx){
 stmt_t*q=prepare("SELECT a,b,c,d FROM highlights WHERE book=? AND page=? AND type=? ORDER BY id");if(!q)return;
 sqlite3_bind_int(q,1,book);sqlite3_bind_int(q,2,page);sqlite3_bind_int(q,3,type);
 while(sqlite3_step(q)==100)cb(sqlite3_column_int(q,0),sqlite3_column_int(q,1),sqlite3_column_int(q,2),sqlite3_column_int(q,3),ctx);sqlite3_finalize(q);
}
int undo_annotation(int book,int page){stmt_t*q=prepare("DELETE FROM highlights WHERE id=(SELECT MAX(id) FROM highlights WHERE book=? AND page=?)");if(!q)return 0;sqlite3_bind_int(q,1,book);sqlite3_bind_int(q,2,page);return done(q);}
int orientation(int book,int value){
 stmt_t*q=prepare(value<0?"SELECT turn FROM orientation WHERE book=?":"INSERT OR REPLACE INTO orientation(book,turn) VALUES(?,?)");if(!q)return 0;
 sqlite3_bind_int(q,1,book);if(value>=0){sqlite3_bind_int(q,2,value);return done(q);}
 int n=sqlite3_step(q)==100?sqlite3_column_int(q,0):0;sqlite3_finalize(q);return n;
}
W *reading_chat(void){
    stmt_t*q=prepare("SELECT url FROM reading_chat WHERE id=1");
    if(!q)return 0;
    W*url=sqlite3_step(q)==100?dupw(sqlite3_column_text16(q,0)):0;
    sqlite3_finalize(q);return url;
}
int save_reading_chat(const W*url){
    stmt_t*q=prepare("INSERT OR REPLACE INTO reading_chat(id,url) VALUES(1,?)");
    if(!q)return 0;
    textparam(q,1,url);return done(q);
}

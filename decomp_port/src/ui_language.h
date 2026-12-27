#pragma once
/* A bounded UTF-8 dictionary. Keys are the original labels or format strings.
 * A missing line always falls back to the original. */
static char ui_dictionary[24577];
static struct { const char *key,*value; } ui_words[256];
static unsigned ui_count;

static int ui_formats_match(const char *key,const char *value){
    for(;;){
        key=strchr(key,'%'); value=strchr(value,'%');
        if(!key || !value)return key==value;
        key++;value++;
        while(*key && strchr("0123456789.l",*key)){
            if(*key++!=*value++)return 0;
        }
        if(!*key || !strchr("dsuX%",*key) || *key++!=*value++)return 0;
    }
}
static void ui_read_language(const char *path){
    ui_count=0;
    FILE *fp=fopen(path,"rb");
    if(!fp)return;
    size_t n=fread(ui_dictionary,1,sizeof(ui_dictionary),fp);
    int invalid=ferror(fp)||n==sizeof(ui_dictionary)||memchr(ui_dictionary,0,n)!=NULL;
    fclose(fp);
    if(invalid)return;
    ui_dictionary[n]=0;
    char *line=ui_dictionary;
    while(line && ui_count<256){
        char *next=strchr(line,'\n');
        if(next)*next++=0;
        size_t len=strlen(line);
        if(len && line[len-1]=='\r')line[len-1]=0;
        char *val=strchr(line,'\t');
        if(*line!='#' && val && val!=line && val[1]){
            *val++=0;
            const uint8_t *p=(const uint8_t *)val;
            while(*p>=32){
                uint32_t cp;
                ssize_t used=decode_utf8(&cp,p);
                if(used<=0 || cp==127)break;
                p+=used;
            }
            if(!*p && strlen(val)<=192 && ui_formats_match(line,val)){
                ui_words[ui_count].key=line;
                ui_words[ui_count++].value=val;
            }
        }
        line=next;
    }
}
static const char *ui_tr(const char *key){
    if(key)for(unsigned i=0;i<ui_count;i++)
        if(!strcmp(ui_words[i].key,key))return ui_words[i].value;
    return key;
}

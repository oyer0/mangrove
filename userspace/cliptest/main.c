/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Explicitly staged native clipboard qualification; not a normal image app. */
#include <mangrove.h>
#include <mg/clipboard.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#define LENGTH (8U * 1024U * 1024U)
static const u8 pattern[8] = {0xF0,0x9F,0x8C,0xB1,'\n',' ','\t',0};
static u8 pattern_byte(usize position)
{
    return position<5 || position>=LENGTH-3 ? 'x' : pattern[(position-5)%8];
}
#define REQUIRE(condition) do { if (!(condition)) { \
    printf("cliptest: FAIL line %u\n", (unsigned)__LINE__); return 1; } } while (0)

static const char client_text[] = "native client \xF0\x9F\x8C\xB1\nsecond row\tend";
static const char transfer_path[] = "/temp/clip-session.bin";

typedef struct {
    u64 session, generation, read_token, write_token, prepared_at;
    u32 uid;
} session_transfers_t;

static int save_bytes(const char *path, const void *bytes, usize size)
{
    mg_handle_t handle;
    REQUIRE(file_create_contents(path, bytes, size, &handle) == MG_OK);
    REQUIRE(handle_close(handle) == MG_OK);
    return 0;
}

static int exchange_with_reed(void)
{
    mg_clipboard_info_t reed, client;
    char *bytes;
    usize size;

    REQUIRE(clipboard_query_format(0, &reed) == MG_OK);
    REQUIRE(reed.formats == 1 && reed.generation != 0 &&
            !strcmp(reed.format, MG_CLIPBOARD_TEXT));
    REQUIRE(clipboard_query_format(1, &client) == MG_ERR_NOT_FOUND);
    REQUIRE(clipboard_get_text(256, &bytes, &size) == MG_OK);
    REQUIRE(size == reed.size);
    REQUIRE(save_bytes("/temp/clip-from-reed.txt", bytes, size) == 0);
    free(bytes);
    REQUIRE(clipboard_query_format(0, &client) == MG_OK &&
            client.generation == reed.generation);

    REQUIRE(clipboard_set_text(client_text, sizeof(client_text) - 1U) == MG_OK);
    REQUIRE(clipboard_query_format(0, &client) == MG_OK);
    REQUIRE(client.formats == 1 && client.generation > reed.generation &&
            client.size == sizeof(client_text) - 1U &&
            !strcmp(client.format, MG_CLIPBOARD_TEXT));
    printf("cliptest: %s size=%llu generation=%llu\n", reed.format,
           (unsigned long long)reed.size, (unsigned long long)reed.generation);
    puts("cliptest: PASS exchange");
    return 0;
}

static int prepare_logout(void)
{
    session_transfers_t saved = {0};
    mg_identity_t identity;
    mg_clipboard_info_t info;
    mg_clipboard_transfer_t reader, writer;

    REQUIRE(process_get_identity(&identity) == MG_OK && identity.uid != 0);
    REQUIRE(process_get_session_id(&saved.session) == MG_OK && saved.session != 0);
    REQUIRE(clipboard_query_format(0, &info) == MG_OK);
    REQUIRE(info.size == sizeof(client_text) - 1U);
    REQUIRE(clipboard_read_begin(info.format, &reader) == MG_OK);
    REQUIRE(clipboard_publish_begin(info.format, 1, &writer) == MG_OK);
    REQUIRE(clipboard_write(&writer, "x", 1) == MG_OK);
    saved.uid = identity.uid;
    saved.generation = info.generation;
    saved.read_token = reader.token;
    saved.write_token = writer.token;
    saved.prepared_at = uptime_ms();
    REQUIRE(save_bytes(transfer_path, &saved, sizeof(saved)) == 0);
    /* Deliberately abandon both transfers. Process exit closes the handles,
     * leaving the daemon state for the subsequent logout to retire. */
    puts("cliptest: PASS prepared logout");
    return 0;
}

static int verify_relogin(void)
{
    session_transfers_t saved;
    mg_identity_t identity;
    mg_session_id_t session;
    mg_clipboard_info_t info;
    char byte = '\0';
    usize size;
    mg_result_t file = file_open(transfer_path, MG_OPEN_READ);
    REQUIRE(file > 0);
    REQUIRE(object_read(file, &saved, sizeof(saved)) == sizeof(saved));
    REQUIRE(object_read(file, &byte, 1) == 0 && handle_close(file) == MG_OK);
    REQUIRE(process_get_identity(&identity) == MG_OK && identity.uid == saved.uid);
    REQUIRE(process_get_session_id(&session) == MG_OK && session > saved.session);
    REQUIRE(uptime_ms() - saved.prepared_at < 30000U); /* Within the transfer lease. */
    REQUIRE(clipboard_query_format(0, &info) == MG_ERR_NOT_FOUND);

    /* Replay the exact old tokens using fresh handles in the new session. */
    mg_clipboard_transfer_t reader = {.token = saved.read_token, .size = 1};
    mg_clipboard_transfer_t writer = {
        .token = saved.write_token, .size = 1, .offset = 1, .writing = true,
    };
    REQUIRE(service_lookup(MG_CLIPBOARD_ENDPOINT, &reader.endpoint) == MG_OK);
    REQUIRE(clipboard_read(&reader, &byte, 1, &size) == MG_ERR_STALE_GENERATION);
    REQUIRE(size == 0 && byte == '\0');
    REQUIRE(clipboard_transfer_close(&reader) == MG_ERR_STALE_GENERATION);
    REQUIRE(service_lookup(MG_CLIPBOARD_ENDPOINT, &writer.endpoint) == MG_OK);
    REQUIRE(clipboard_publish_commit(&writer) == MG_ERR_STALE_GENERATION);
    REQUIRE(clipboard_query_format(0, &info) == MG_ERR_NOT_FOUND);
    REQUIRE(clipboard_set_text("new", 3) == MG_OK);
    REQUIRE(clipboard_query_format(0, &info) == MG_OK &&
            info.generation > saved.generation && info.size == 3);
    printf("cliptest: uid=%u sessions=%llu,%llu generations=%llu,%llu\n", identity.uid,
           (unsigned long long)saved.session, (unsigned long long)session,
           (unsigned long long)saved.generation, (unsigned long long)info.generation);
    puts("cliptest: PASS relogin");
    return 0;
}

static int verify(mg_clipboard_transfer_t *transfer)
{
    char bytes[8192];usize offset=0;
    REQUIRE(transfer->size==LENGTH);
    while(offset<LENGTH) {
        usize got;
        REQUIRE(clipboard_read(transfer,bytes,sizeof(bytes),&got)==MG_OK && got);
        for(usize i=0;i<got;i++) REQUIRE((u8)bytes[i]==pattern_byte(offset+i));
        offset+=got;
    }
    REQUIRE(clipboard_transfer_close(transfer)==MG_OK);
    return 0;
}
static int marker(const char *path)
{
    return save_bytes(path, "ready", 5);
}
static int wait_marker(const char *path)
{
    u64 deadline=uptime_ms()+10000;
    mg_path_info_t info;
    while(uptime_ms()<deadline) {
        mg_result_t result=path_info(path,&info);
        if(result==MG_OK)return 0;
        REQUIRE(result==MG_ERR_NOT_FOUND);
        REQUIRE(process_sleep_ms(1)==MG_OK);
    }
    REQUIRE(false);return 1;
}
int main(int argc,char **argv)
{
    if (argc == 2 && !strcmp(argv[1], "exchange")) return exchange_with_reed();
    if (argc == 2 && !strcmp(argv[1], "prepare")) return prepare_logout();
    if (argc == 2 && !strcmp(argv[1], "relogin")) return verify_relogin();
    if(argc==2 && !strcmp(argv[1],"publish")) {
        char *bytes=malloc(LENGTH);REQUIRE(bytes);
        for(usize i=0;i<LENGTH;i++)bytes[i]=pattern_byte(i);
        u64 begin=uptime_ms();
        REQUIRE(clipboard_set_text(bytes,LENGTH)==MG_OK);
        printf("cliptest: published %u bytes in %llu ms\n",LENGTH,
               (unsigned long long)(uptime_ms()-begin));free(bytes);return 0;
    }
    if(argc==2 && !strcmp(argv[1],"pinned")) {
        mg_clipboard_transfer_t transfer;
        REQUIRE(clipboard_read_begin(MG_CLIPBOARD_TEXT,&transfer)==MG_OK);
        REQUIRE(marker("/temp/clip-ready")==0);
        REQUIRE(wait_marker("/temp/clip-go")==0);
        return verify(&transfer);
    }
    REQUIRE(argc==2 && !strcmp(argv[1],"suite"));
    u64 publication_start=uptime_ms();
    const char *publish_argv[]={"/bin/cliptest","publish"};
    mg_result_t child=process_spawn_argv(publish_argv,
        sizeof(publish_argv)/sizeof(publish_argv[0]));i32 status;
    REQUIRE(child>0 && process_wait(child,&status)==MG_OK && status==0);
    REQUIRE(handle_close(child)==MG_OK);
    printf("cliptest: publisher spawn, 8-MiB upload and exit in %llu ms\n",
           (unsigned long long)(uptime_ms()-publication_start));
    mg_clipboard_transfer_t transfer;
    REQUIRE(clipboard_read_begin(MG_CLIPBOARD_TEXT,&transfer)==MG_OK);
    u64 begin=uptime_ms();REQUIRE(verify(&transfer)==0);
    printf("cliptest: read %u bytes after publisher exit in %llu ms\n",LENGTH,
           (unsigned long long)(uptime_ms()-begin));
    const char *pinned_argv[]={"/bin/cliptest","pinned"};
    child=process_spawn_argv(pinned_argv,
        sizeof(pinned_argv)/sizeof(pinned_argv[0]));REQUIRE(child>0);
    REQUIRE(wait_marker("/temp/clip-ready")==0);
    REQUIRE(clipboard_set_text("replacement",11)==MG_OK);
    REQUIRE(marker("/temp/clip-go")==0);
    REQUIRE(process_wait(child,&status)==MG_OK && status==0);
    REQUIRE(handle_close(child)==MG_OK);
    char *text;usize size;
    REQUIRE(clipboard_get_text(11,&text,&size)==MG_OK && size==11 &&
            !memcmp(text,"replacement",11));free(text);
    REQUIRE(clipboard_read_begin("image/png",&transfer)==MG_ERR_UNSUPPORTED);
    REQUIRE(clipboard_publish_begin(MG_CLIPBOARD_TEXT,100,&transfer)==MG_OK);
    REQUIRE(clipboard_write(&transfer,"incomplete",10)==MG_OK);
    REQUIRE(clipboard_transfer_close(&transfer)==MG_OK);
    REQUIRE(clipboard_get_text(11,&text,&size)==MG_OK && size==11 &&
            !memcmp(text,"replacement",11));free(text);
    REQUIRE(clipboard_set_text("",0)==MG_OK);
    REQUIRE(clipboard_get_text(0,&text,&size)==MG_OK && !size);free(text);
    REQUIRE(clipboard_clear()==MG_OK);
    REQUIRE(clipboard_query(&(mg_clipboard_info_t){0})==MG_ERR_NOT_FOUND);
    puts("cliptest: PASS publisher-exit, 8-MiB UTF-8, pinned replacement, cancellation, empty and absent");
    return 0;
}

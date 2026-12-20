#include "control.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

static spec_t spec;
static int writes, reads;
static const char *ack;
static const char *values[3];
#define ROW "[{\"did\":\"test.1\",\"siid\":2,\"piid\":1,\"code\":"
#define ON ROW "0,\"value\":true}]"
#define OFF ROW "0,\"value\":false}]"

static cJSON *send(const char *path, const char *body)
{
    assert(body && strstr(body, "\"did\":\"test.1\""));
    if (!strcmp(path, "/miotspec/prop/set")) {
        assert(!writes && !reads && strstr(body, "\"value\":true"));
        writes++;
        return ack ? cJSON_Parse(ack) : NULL;
    }
    assert(!strcmp(path, "/miotspec/prop/get") && writes == 1 && reads < 3);
    assert(!strstr(body, "\"value\""));
    const char *data = values[reads++];
    return data ? cJSON_Parse(data) : NULL;
}

static void pause_ms(unsigned ms)
{
    assert(ms > 0 && spec.props[0].value == 0);
}

static const char *run(const char *accept, const char *r0, const char *r1, const char *r2)
{
    spec.count = 1;
    spec.props[0] = (spec_prop_t){.siid=2, .piid=1, .known=true, .writable=true, .kind=SPEC_BOOL};
    writes = reads = 0;
    ack = accept;
    values[0] = r0;
    values[1] = r1;
    values[2] = r2;
    const char *message = write_and_read("test.1", &spec, 0, 1, send, pause_ms);
    assert(writes == 1);
    return message;
}

int main(void)
{
    assert(!strcmp(run(ROW "1}]", OFF, NULL, ON), "已回读确认"));
    assert(reads == 3 && spec.props[0].known && spec.props[0].value == 1);
    assert(!strcmp(run(ROW "0}]", OFF, OFF, OFF), "回读值与目标不符"));
    assert(reads == 3 && spec.props[0].known && spec.props[0].value == 0);
    assert(!strcmp(run(NULL, ON, NULL, NULL), "写入未确认，已显示回读值"));
    assert(reads == 1 && spec.props[0].value == 1);
    assert(!strcmp(run(ROW "0}]", NULL, NULL, NULL), "回读失败，当前状态未知"));
    assert(reads == 3 && !spec.props[0].known);
    write_and_read("test.1", &spec, 0, 1, send, pause_ms);
    assert(writes == 1); // unknown cannot be written
    puts("control: PASS (delayed/stale/lost acknowledgement, timeout, no duplicate writes)");
}

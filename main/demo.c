#include "demo.h"
#include <string.h>

static double levels[6][3];

void demo_load(catalog_t *cat)
{
    static const double initial[6][3] = {{1, 75, 3800}, {1, 25, 0}, {0, 0, 0},
                                        {1, 1, 0}, {23.5, 52, 0}, {0, 0, 0}};
    memcpy(levels, initial, sizeof(levels));
    memset(cat, 0, sizeof(*cat));
    cat->home_count = 1;
    strcpy(cat->homes[0].name, "我的家");
    const char *rooms[] = {"客厅", "卧室", "书房"};
    cat->room_count = 3;
    for (int i = 0; i < 3; i++) strcpy(cat->rooms[i].name, rooms[i]);
    static const device_t items[] = {
        {.name="客厅主灯", .room=0, .model="demo.light", .online=true},
        {.name="变频空调", .room=0, .model="demo.aircondition", .online=true},
        {.name="智能插座", .room=2, .model="demo.plug", .online=true},
        {.name="玄关摄像机", .room=0, .model="demo.camera", .online=true},
        {.name="温湿度计", .room=1, .model="demo.sensor", .online=true},
        {.name="卧室电视", .room=1, .model="demo.tv", .online=true},
    };
    memcpy(cat->devices, items, sizeof(items));
    cat->device_count = 6;
    cat->scene_count = 2;
    strcpy(cat->scenes[0].name, "回家模式");
    strcpy(cat->scenes[1].name, "晚安模式");
}

void demo_device(int i, spec_t *s)
{
    memset(s, 0, sizeof(*s));
    if (i < 0 || i >= 6) return;
    spec_prop_t *p = s->props;
    s->count = 1;
    p[0] = (spec_prop_t){.name="电源", .kind=SPEC_BOOL, .primary=true, .writable=true};
    if (i == 0) {
        s->count = 3;
        p[1] = (spec_prop_t){.name="亮度", .kind=SPEC_NUMBER, .unit="%", .min=1, .max=100, .step=1, .writable=true};
        p[2] = (spec_prop_t){.name="色温", .kind=SPEC_NUMBER, .unit="K", .min=2700, .max=6500, .step=100, .writable=true};
    } else if (i == 1) {
        s->count = 3;
        p[1] = (spec_prop_t){.name="目标温度", .kind=SPEC_NUMBER, .unit="°C", .min=16, .max=31, .step=0.5, .writable=true};
        p[2] = (spec_prop_t){.name="模式", .kind=SPEC_ENUM, .option_count=3, .writable=true,
                             .options={{"制冷",0}, {"制热",1}, {"送风",2}}};
    } else if (i == 3) {
        s->count = 2;
        p[1] = (spec_prop_t){.name="移动侦测", .kind=SPEC_BOOL, .writable=true};
    } else if (i == 4) {
        s->count = 2;
        p[0] = (spec_prop_t){.name="温度", .kind=SPEC_NUMBER, .unit="°C"};
        p[1] = (spec_prop_t){.name="相对湿度", .kind=SPEC_NUMBER, .unit="%"};
    } else if (i == 5) {
        strcpy(p[0].name, "静音");
        p[0].primary = false;
    }
    for (int j = 0; j < s->count; j++) {
        p[j].known = true;
        p[j].value = levels[i][j];
    }
}

void demo_change(int index, int property, double value)
{
    if (index >= 0 && index < 6 && property >= 0 && property < 3) levels[index][property] = value;
}

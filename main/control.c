#include "control.h"
#include "props.h"
#include <math.h>

const char *write_and_read(const char *did, spec_t *s, int k, double target,
                           mi_transport_t send, mi_delay_t delay)
{
    if (!s || k < 0 || k >= s->count || k >= SPEC_MAX_PROPS) return "没有找到属性";
    spec_prop_t *p = &s->props[k];
    char *request = props_set(did, p, target);
    if (!request) return "属性不可写或数值越界";
    cJSON *ack = send("/miotspec/prop/set", request);
    cJSON_free(request);
    bool accepted = props_accepted(ack, did, p);
    cJSON_Delete(ack);
    // An ambiguous response can follow an applied command. Never resend the
    // write. The UI can only receive a value returned by a matching read.
    for (int i = 0; i < 3; i++) {
        delay(i ? 850 : 450);
        request = props_get(did, s, k, 1);
        cJSON *res = request ? send("/miotspec/prop/get", request) : NULL;
        cJSON_free(request);
        props_read(res, did, s, k, 1);
        cJSON_Delete(res);
        if (!accepted || (p->known && fabs(p->value - target) < 1e-5)) break;
    }
    if (!p->known) return "回读失败，当前状态未知";
    if (!accepted) return "写入未确认，已显示回读值";
    if (fabs(p->value - target) >= 1e-5) return "回读值与目标不符";
    return "已回读确认";
}

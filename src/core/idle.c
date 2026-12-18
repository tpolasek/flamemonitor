#include "core/idle.h"

#include "config.h"

void idle_init(idle_state_t *st)
{
    st->off = false;
    st->dozing = false;
    st->off_since_s = 0u;
}

idle_action_t idle_update(idle_state_t *st, bool temp_valid, float temp_c, uint32_t now_s)
{
    /* An unusable reading is not evidence the fire is out, so stay awake and let the
     * fault reach the screen rather than sleeping through it. */
    if (!temp_valid) {
        st->off = false;
        st->dozing = false;
        return IDLE_RUN;
    }

    if (temp_c > IDLE_OFF_C) {
        bool was_dozing = st->dozing;
        st->off = false;
        st->dozing = false;
        return was_dozing ? IDLE_WAKE : IDLE_RUN;
    }

    /* a relight restarts the hour, so a stove that flaps around the threshold while
     * it dies down still has to be cold for a full IDLE_AFTER_S to be left alone */
    if (!st->off) {
        st->off = true;
        st->off_since_s = now_s;
    }

    if (now_s - st->off_since_s < IDLE_AFTER_S) return IDLE_RUN;

    st->dozing = true;
    return IDLE_SLEEP;
}

idle_action_t idle_touch(idle_state_t *st, uint32_t now_s)
{
    bool was_dozing = st->dozing;
    st->dozing = false;
    /* the flue is still cold, so the count starts over rather than stopping */
    if (st->off) st->off_since_s = now_s;
    return was_dozing ? IDLE_WAKE : IDLE_RUN;
}

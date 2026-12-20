#include <string.h>

#include "pos_core.h"
#include "pos_core_suites.h"
#include "test_util.h"

#define LOG_MAX 16

typedef struct Fixture Fixture;

typedef struct {
    Fixture* f;
    int id;
} Sub;

struct Fixture {
    PosPubSub* ps;
    int log[LOG_MAX];
    int log_len;
    const void* last_message;
    Sub subs[4];
    PosSubscription* handles[4];
    int calls[4];
    // Behaviour switches for the callbacks below.
    int unsubscribe_self_id;      ///< this subscriber unsubscribes itself, once
    int unsubscribe_other_by;     ///< this subscriber unsubscribes ...
    int unsubscribe_other_id;     ///< ... this one
    int subscribe_new_by;         ///< this subscriber adds subscriber 3, once
};

static void record_call(const void* message, void* ctx) {
    Sub* s = ctx;
    Fixture* f = s->f;
    if (f->log_len < LOG_MAX) f->log[f->log_len++] = s->id;
    f->last_message = message;
    f->calls[s->id]++;

    if (f->unsubscribe_self_id == s->id) {
        f->unsubscribe_self_id = -1;
        pos_pubsub_unsubscribe(f->ps, f->handles[s->id]);
        f->handles[s->id] = NULL;
    }
    if (f->unsubscribe_other_by == s->id) {
        f->unsubscribe_other_by = -1;
        pos_pubsub_unsubscribe(f->ps, f->handles[f->unsubscribe_other_id]);
        f->handles[f->unsubscribe_other_id] = NULL;
    }
    if (f->subscribe_new_by == s->id) {
        f->subscribe_new_by = -1;
        f->handles[3] = pos_pubsub_subscribe(f->ps, record_call, &f->subs[3]);
    }
}

static bool fixture_init(Fixture* f, int subscribers) {
    memset(f, 0, sizeof(*f));
    f->unsubscribe_self_id = -1;
    f->unsubscribe_other_by = -1;
    f->subscribe_new_by = -1;
    f->ps = pos_pubsub_alloc();
    if (f->ps == NULL) return false;
    for (int i = 0; i < 4; i++) {
        f->subs[i].f = f;
        f->subs[i].id = i;
    }
    for (int i = 0; i < subscribers; i++) {
        f->handles[i] = pos_pubsub_subscribe(f->ps, record_call, &f->subs[i]);
        if (f->handles[i] == NULL) return false;
    }
    return true;
}

static void fixture_clear_log(Fixture* f) {
    f->log_len = 0;
}

POS_TEST(subscription_order) {
    Fixture f;
    POS_REQUIRE(fixture_init(&f, 3));
    const int message = 5;
    pos_pubsub_publish(f.ps, &message);
    POS_EXPECT_EQ_INT(f.log_len, 3);
    POS_EXPECT_EQ_INT(f.log[0], 0);
    POS_EXPECT_EQ_INT(f.log[1], 1);
    POS_EXPECT_EQ_INT(f.log[2], 2);
    POS_EXPECT(f.last_message == &message);
    pos_pubsub_free(f.ps);
}

POS_TEST(unsubscribed_gets_nothing) {
    Fixture f;
    POS_REQUIRE(fixture_init(&f, 3));
    pos_pubsub_unsubscribe(f.ps, f.handles[1]);
    pos_pubsub_publish(f.ps, NULL);
    POS_EXPECT_EQ_INT(f.log_len, 2);
    POS_EXPECT_EQ_INT(f.log[0], 0);
    POS_EXPECT_EQ_INT(f.log[1], 2);
    POS_EXPECT_EQ_INT(f.calls[1], 0);
    // Re-subscribing appends at the end.
    f.handles[1] = pos_pubsub_subscribe(f.ps, record_call, &f.subs[1]);
    POS_REQUIRE(f.handles[1] != NULL);
    fixture_clear_log(&f);
    pos_pubsub_publish(f.ps, NULL);
    POS_EXPECT_EQ_INT(f.log_len, 3);
    POS_EXPECT_EQ_INT(f.log[2], 1);
    pos_pubsub_free(f.ps);
}

POS_TEST(unsubscribe_self_in_callback) {
    Fixture f;
    POS_REQUIRE(fixture_init(&f, 3));
    f.unsubscribe_self_id = 1;
    pos_pubsub_publish(f.ps, NULL);
    POS_EXPECT_EQ_INT(f.log_len, 3);  // 0, 1 (unsubscribes itself), 2
    fixture_clear_log(&f);
    pos_pubsub_publish(f.ps, NULL);
    POS_EXPECT_EQ_INT(f.log_len, 2);
    POS_EXPECT_EQ_INT(f.log[0], 0);
    POS_EXPECT_EQ_INT(f.log[1], 2);
    POS_EXPECT_EQ_INT(f.calls[1], 1);
    pos_pubsub_free(f.ps);
}

POS_TEST(unsubscribe_other_in_callback) {
    Fixture f;
    POS_REQUIRE(fixture_init(&f, 3));
    f.unsubscribe_other_by = 0;
    f.unsubscribe_other_id = 2;   // later in the list: must not run in this publish
    pos_pubsub_publish(f.ps, NULL);
    POS_EXPECT_EQ_INT(f.log_len, 2);
    POS_EXPECT_EQ_INT(f.log[0], 0);
    POS_EXPECT_EQ_INT(f.log[1], 1);
    POS_EXPECT_EQ_INT(f.calls[2], 0);
    pos_pubsub_free(f.ps);
}

POS_TEST(subscribe_in_callback_sees_next_message) {
    Fixture f;
    POS_REQUIRE(fixture_init(&f, 2));
    f.subscribe_new_by = 0;
    pos_pubsub_publish(f.ps, NULL);
    POS_REQUIRE(f.handles[3] != NULL);
    POS_EXPECT_EQ_INT(f.log_len, 2);
    POS_EXPECT_EQ_INT(f.calls[3], 0);
    fixture_clear_log(&f);
    pos_pubsub_publish(f.ps, NULL);
    POS_EXPECT_EQ_INT(f.log_len, 3);
    POS_EXPECT_EQ_INT(f.log[2], 3);
    POS_EXPECT_EQ_INT(f.calls[3], 1);
    pos_pubsub_free(f.ps);   // frees the remaining subscriptions as well
}

// A slow callback publishing in another thread; unsubscribe from the test
// thread must not return while it runs.
typedef struct {
    PosPubSub* ps;
    volatile int entered;
    volatile int left;
} SlowCtx;

static void slow_callback(const void* message, void* ctx) {
    (void)message;
    SlowCtx* c = ctx;
    test_store(&c->entered, 1);
    pos_delay_ms(100);   // deliberately blocking, for the test only
    test_store(&c->left, 1);
}

static int32_t slow_publisher(void* p) {
    SlowCtx* c = p;
    pos_pubsub_publish(c->ps, NULL);
    return 0;
}

POS_TEST(unsubscribe_waits_for_running_callback) {
    SlowCtx c = { pos_pubsub_alloc(), 0, 0 };
    POS_REQUIRE(c.ps != NULL);
    PosSubscription* sub = pos_pubsub_subscribe(c.ps, slow_callback, &c);
    POS_REQUIRE(sub != NULL);
    PosThread* t = test_thread_start("ps_pub", slow_publisher, &c);
    POS_REQUIRE(t != NULL);
    POS_EXPECT(test_wait_for(&c.entered, 1));
    pos_pubsub_unsubscribe(c.ps, sub);
    POS_EXPECT_EQ_INT(test_load(&c.left), 1);
    POS_EXPECT_EQ_INT(test_thread_finish(t), 0);
    pos_pubsub_free(c.ps);
}

POS_TEST(bad_arguments) {
    PosPubSub* ps = pos_pubsub_alloc();
    POS_REQUIRE(ps != NULL);
    POS_EXPECT(pos_pubsub_subscribe(NULL, record_call, NULL) == NULL);
    POS_EXPECT(pos_pubsub_subscribe(ps, NULL, NULL) == NULL);
    pos_pubsub_unsubscribe(ps, NULL);
    pos_pubsub_unsubscribe(NULL, NULL);
    pos_pubsub_publish(NULL, NULL);
    pos_pubsub_publish(ps, NULL);  // no subscribers
    pos_pubsub_free(ps);
    pos_pubsub_free(NULL);
}

static const PosTestCase k_cases[] = {
    POS_CASE(subscription_order),
    POS_CASE(unsubscribed_gets_nothing),
    POS_CASE(unsubscribe_self_in_callback),
    POS_CASE(unsubscribe_other_in_callback),
    POS_CASE(subscribe_in_callback_sees_next_message),
    POS_CASE(unsubscribe_waits_for_running_callback),
    POS_CASE(bad_arguments),
};
const PosTestSuite pos_core_suite_pubsub = POS_SUITE("pubsub", k_cases);

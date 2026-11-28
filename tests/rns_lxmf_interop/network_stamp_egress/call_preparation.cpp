#include "platform/ui/reticulum_call_preparation.h"
#include <cassert>
#include <cstdio>

int main()
{
    using namespace platform::ui::reticulum_call;
    CallPreparation owner;
    const auto a = owner.begin();
    assert(a && owner.current(a) && !owner.begin());
    assert(!owner.claim({}) && owner.claim(a) && !owner.claim(a));
    assert(owner.cancel(a) && !owner.commit(a)); // Hangup during external hook.
    const auto b = owner.begin();
    assert(b && b.value != a.value && !owner.cancel(a));
    assert(owner.current(b) && owner.claim(b));
    owner.invalidate(); // Incoming/configuration wins before final publication.
    assert(!owner.commit(b));
    const auto c = owner.begin();
    assert(!owner.cancel(b) && owner.current(c));
    assert(!owner.commit(c) && owner.claim(c) && owner.commit(c));
    assert(!owner.active() && !owner.current(c) && !owner.commit(c));
    std::puts("call preparation token/cancel/finalization controls passed");
}

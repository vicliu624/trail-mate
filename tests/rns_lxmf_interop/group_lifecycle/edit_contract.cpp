#include "app/app_config_edit.h"
#include <cassert>
#include <cstdio>
#include <utility>

namespace
{
struct Owner
{
    unsigned commits = 0, cancels = 0, writes = 0, checks = 0;
    bool admitted = true, write_ok = true;
    static void commit(void* pointer, app::AppConfigChangeSet)
    {
        ++static_cast<Owner*>(pointer)->commits;
    }
    static void cancel(void* pointer) { ++static_cast<Owner*>(pointer)->cancels; }
    static bool persist(void* pointer, app::AppConfigChangeSet changes)
    {
        auto& self = *static_cast<Owner*>(pointer);
        if (changes.empty())
        {
            ++self.checks;
            return self.admitted;
        }
        ++self.writes;
        return self.admitted && self.write_ok;
    }
};
app::AppConfig config;
} // namespace

int main()
{
    Owner first;
    {
        app::AppConfigEdit legacy(&config, &first, &Owner::commit, &Owner::cancel);
        assert(!legacy.supportsPersistence() && !legacy.persist(app::AppConfigChangeSet::mesh()));
        legacy.commit(app::AppConfigChangeSet::mesh());
        assert(!legacy && first.commits == 1 && first.cancels == 0 && first.writes == 0);
    }
    Owner second;
    {
        app::AppConfigEdit source(&config, &second, &Owner::commit, &Owner::cancel, &Owner::persist);
        assert(source.supportsPersistence() && source.persist(app::AppConfigChangeSet::none()));
        assert(second.checks == 1 && second.writes == 0);
        second.admitted = false;
        assert(!source.persist(app::AppConfigChangeSet::none()) && source);
        second.admitted = true;
        app::AppConfigEdit moved(std::move(source));
        assert(!source && !source.persist(app::AppConfigChangeSet::mesh()));
        assert(moved.persist(app::AppConfigChangeSet::mesh()) && second.writes == 1);
        app::AppConfigEdit destination(&config, &first, &Owner::commit, &Owner::cancel);
        destination = std::move(moved);
        assert(first.cancels == 1 && !moved && destination.supportsPersistence());
        assert(destination.persist(app::AppConfigChangeSet::mesh()) && second.writes == 2);
        destination.finishPersisted();
        assert(!destination && second.cancels == 1 && second.commits == 0);
    }
    assert(first.cancels == 1 && second.cancels == 1);
    {
        app::AppConfigEdit ordinary(&config, &second, &Owner::commit, &Owner::cancel, &Owner::persist);
        ordinary.commit(app::AppConfigChangeSet::mesh());
        assert(second.commits == 1 && second.writes == 2 && second.cancels == 1);
    }
    {
        app::AppConfigEdit failing(&config, &second, &Owner::commit, &Owner::cancel, &Owner::persist);
        second.write_ok = false;
        assert(!failing.persist(app::AppConfigChangeSet::mesh()) && failing);
    }
    assert(second.cancels == 2 && second.commits == 1);
    std::puts("{\"passed\":8,\"scope\":\"legacy commit, admission, move construction/assignment, cancel and persist lock lifetime\"}");
}

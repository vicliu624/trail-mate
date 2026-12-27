#pragma once

int test_offers(const std::string& mode)
{
    ThemeIO io;
    auto db = std::make_unique<library::Session>(io);
    assert(db->recover() && db->find(nullptr, 1, true) && db->count == 2);
    assert(!std::strcmp(db->selected.id, "ridge.offer"));
    Digest chosen;
    assert(db->selected.reference(chosen));
    const bool offered = db->selected.offered();
    const auto change = [&](bool install)
    { return library::set_installed(io, chosen, install); };
    if (mode == "offer-observe")
    {
        assert(offered && !db->schedule(1) && !db->schedule(2));
        assert(!db->find(&chosen) && db->count == 1);
        assert(!library::select(io, 1, &chosen) && !library::select(io, 2, &chosen));
        assert(!change(false));
    }
    else if (mode == "offer-corrupt" || mode == "offer-busy")
    {
        media::sd::busy_layout_once = mode == "offer-busy";
        assert(offered && !change(true) && io.busy() == (mode == "offer-busy"));
    }
    else if (mode == "offer-flush" || mode == "offer-flush-uninstall")
    {
        media::sd::fail_flush = true;
        assert(!change(offered) && !media::sd::fail_flush);
    }
    else if (mode == "offer-install")
    {
        Digest other = chosen;
        other.bytes[0] ^= 1;
        assert(offered && !library::set_installed(io, other, true));
        assert(change(true) && !change(true));
    }
    else if (mode == "offer-activate")
    {
        assert(!offered && library::select(io, 2, &chosen) && !change(false));
    }
    else if (mode == "offer-uninstall")
    {
        assert(!offered && !db->protected_release(chosen));
        assert(change(false) && !change(false));
    }
    else
    {
        Record record;
        LayoutDirectory layouts{};
        bool grid = false;
        assert(library::restore(io, record, layouts, grid) == Choice::Term);
        assert(!offered && !change(false));
        if (mode == "offer-switch")
        {
            assert(grid && library::provider.native);
            assert(db->find(nullptr) && !std::strcmp(db->selected.id, "trailmate.term"));
            Digest official;
            assert(db->selected.reference(official) && library::select(io, 1, &official));
        }
        else if (mode == "offer-previous")
        {
            assert(!grid && !library::provider.native && library::same(db->state.previous, chosen));
            assert(library::select(io, 0));
        }
        else
        {
            assert(mode == "offer-restore" && library::provider.native);
            assert(library::select(io, 0) && !change(false)); // Still mounted.
        }
    }
    std::printf("catalog %s passed\n", mode.c_str());
    return 0;
}

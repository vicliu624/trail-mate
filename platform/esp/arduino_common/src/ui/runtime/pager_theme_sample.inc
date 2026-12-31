// Read-only miniature of the reviewed dashboard. Never switch the live LVGL
// provider, trust a path from the UI, or use files from another media session.
bool read_pager_sample(PagerThemeSample& sample, bool alternate)
{
#if TM_SIGNED_LIBRARY
    if (!review.text.valid || !review.count || !media::current(review.session)) return false;
    using platform::memory::createPsram;
    using platform::memory::PsramPtr;
    struct Scratch
    {
        ThemeIO io;
        library::Receipt proof;
        library::Active dir;
        LayoutDirectory plans;
        char path[160];
        uint8_t data[12 + 64 * 64 * 3];
    };
    PsramPtr<Scratch> work(createPsram<Scratch>());
    if (!work) return false;
    auto& io = work->io;
    auto& proof = work->proof;
    auto& dir = work->dir;
    auto& path = work->path;
    {
        PsramPtr<library::Session> session(createPsram<library::Session>(io));
        if (!session || !session->find(&review.chosen, 0, true, nullptr, review.text.scope) ||
            !session->selected.directory(dir.prefix, sizeof(dir.prefix)) ||
            !library::join(path, sizeof(path), dir.prefix, "release.bin") ||
            io.read(Root::SD, path, &proof, sizeof(proof)) != Read::Ok || !proof.verify(session->selected)) return false;
        dir.assets = session->selected.assets;
        dir.layout = session->selected.layout;
    }
    work->plans.visual = &sample.design;
    if (!library::join(path, sizeof(path), dir.prefix, "theme.tmb")) return false;
    const FilePin pin{path, store::load(proof.sizes[2]), dir.layout};
    if (!io.readTheme(Root::SD, pin, kPins.profile, sample.theme, &work->plans, alternate))
        return false;
    dir.native = !sample.theme.console;
    sample.layout = work->plans.get(Route::Dashboard);
    // Sample a fixed set of application icons from the authenticated asset
    // index. Downsample both planes into page-owned RGB565A8 thumbnails.
    constexpr unsigned ids[] = {8, 9, 15, 29, 36, 30, 39, 10, 1, 13, 7, 21};
    static_assert(sizeof(ids) / sizeof(ids[0]) == PagerThemeSample::slots);
    constexpr unsigned edge = PagerThemeSample::edge;
    const unsigned cells = sample.layout.columns() * sample.layout.rows();
    for (unsigned i = 0; i < PagerThemeSample::slots && (!cells || i < cells); ++i)
    {
        const unsigned id = ids[i];
        const auto& asset = kAssets[1][id - 1];
        if (asset.w != 64 || asset.h != 64) return false;
        Digest expected{};
        PsramPtr<library::AssetReader> reader(createPsram<library::AssetReader>());
        if (!reader || !reader->verify(dir, review.session, id, &expected)) return false;
        const int n = std::snprintf(path, sizeof(path), "%s/assets/%u.bin", dir.prefix, id);
        if (n <= 0 || unsigned(n) >= sizeof(path) ||
            io.read(Root::SD, path, work->data, sizeof(work->data)) != Read::Ok ||
            !io.match(work->data, sizeof(work->data), expected)) return false;
        const auto* src = work->data + 12;
        auto* dst = sample.icons[i];
        for (unsigned y = 0; y < edge; ++y)
        {
            for (unsigned x = 0; x < edge; ++x)
            {
                const unsigned pixel = ((2 * y + 1) * 32 / edge) * 64 + (2 * x + 1) * 32 / edge;
                const unsigned pos = y * edge + x;
                std::memcpy(dst + 2 * pos, src + 2 * pixel, 2);
                dst[2 * edge * edge + pos] = src[2 * 64 * 64 + pixel];
            }
        }
    }
    return io.current() && io.session() == review.session;
#else
    (void)sample;
    (void)alternate;
    return false;
#endif
}

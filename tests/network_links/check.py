"""Run the network page's production pool and anchor code with a fake event receiver."""
import os
from pathlib import Path
import subprocess
import tempfile

source = (Path(__file__).resolve().parents[2] /
          "modules/ui_shared/src/ui/screens/network/network_page_shell.cpp").read_text()


def extract(start, end):
    offset = source.index(start)
    return source[offset:source.index(end, offset)]


program = r"""
#include <cassert>
#include <cstdint>
#include <cstring>
constexpr int kAddressTextLen = 128;
namespace micron { constexpr int kMaxAnchorNameBytes = 32; }
struct lv_obj_t { void* events[2]{}; bool valid = true; };
enum { LV_EVENT_KEY, LV_EVENT_CLICKED, LV_ANIM_ON };
void link_event_cb() {}
void lv_obj_add_event_cb(lv_obj_t* obj, void(*)(), int event, void* data)
{ obj->events[event] = data; }
lv_obj_t* last = nullptr;
void lv_obj_scroll_to_view(lv_obj_t* obj, int) { last = obj; }
bool lv_obj_is_valid(lv_obj_t* obj) { return obj->valid; }
template<class T> T* allocate_object_array(size_t n) { return new T[n]; }
template<class T> void release_object_array(T* data, size_t) { delete[] data; }
"""
program += "\n".join(line for line in source.splitlines()
                     if line.startswith(("constexpr std::size_t kInitialPageLinks ",
                                         "constexpr std::size_t kMaxPageLinks ")))
program += "\n" + extract("struct LinkContext", "enum class FormFieldKind")
program += extract("struct MicronAnchor", "struct HistoryEntry")
program += """
struct {
    LinkContext* link_contexts = nullptr;
    size_t link_context_count = 0, link_context_capacity = 0;
    MicronAnchor page_anchors[4]{};
    size_t page_anchor_count = 4;
} g_state;
"""
program += extract("void release_link_context_pool()", "void release_micron_anchor_registry()")
program += extract("bool reserve_link_contexts(", "bool micron_anchor_name_exists(")
program += extract("lv_obj_t* find_micron_anchor(", "const char* log_text(")
program += extract("LinkContext* link_context_for(", "void link_event_cb(")
program += extract("void bind_link_events(", "void clear_viewport()")
program += r"""
int main() {
    lv_obj_t buttons[kMaxPageLinks];
    for (int pass = 0; pass < 100; ++pass) {
        for (size_t i = 0; i < kMaxPageLinks; ++i) {
            auto* link = claim_link_context();
            assert(link);
            link->target[0] = char(i + 1);
            bind_link_events(&buttons[i], link);
        }
        assert(!claim_link_context());
        for (size_t i = 0; i < kMaxPageLinks; ++i)
            for (auto slot : buttons[i].events)
                assert(link_context_for(slot)->target[0] == char(i + 1));
        release_link_context_pool();
        assert(!link_context_for(buttons[0].events[0]));
    }
    lv_obj_t a, b, c, d;
    c.valid = false;
    auto* anchors = g_state.page_anchors;
    anchors[0] = MicronAnchor{"current", &a, true};
    anchors[1] = MicronAnchor{"named", &b, false};
    anchors[2] = MicronAnchor{"removed", &c, true};
    anchors[3] = MicronAnchor{"next", &d, true};
    assert(jump_to_micron_anchor("#", 0) && last == &a);
    assert(jump_to_micron_anchor("#", 1) && last == &d);
    assert(jump_to_micron_anchor("#named", 4) && last == &b);
    assert(!jump_to_micron_anchor("#", 4));
    assert(!jump_to_micron_anchor("#removed", 0));
}
"""
with tempfile.TemporaryDirectory() as tmp:
    exe = Path(tmp) / "links.exe"
    subprocess.run([os.getenv("CXX", "g++"), "-std=c++17", "-x", "c++", "-", "-o", exe],
                   input=program, text=True, check=True)
    subprocess.run([exe], check=True)

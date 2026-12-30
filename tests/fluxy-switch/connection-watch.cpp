#include <nekobox/ui/ConnectionWatch.hpp>
#include <cassert>

int main() {
    Fluxy::ConnectionWatch watch;
    using Notice=Fluxy::ConnectionWatch::Notice;
    auto check=[&](bool success, Notice expected) {
        auto token=watch.begin();
        assert(token && !watch.begin());
        assert(watch.finish(*token,success)==expected);
    };
    check(true,Notice::None);
    check(false,Notice::Lost);
    for(int i=0;i<100;++i)check(false,Notice::None);
    check(true,Notice::Restored);
    check(true,Notice::None);
    check(false,Notice::Lost);
    auto old=watch.begin();
    watch.reset();
    auto current=watch.begin();
    assert(!watch.finish(*old,false));
    assert(watch.finish(*current,true)==Notice::None);
    check(false,Notice::Lost);
}

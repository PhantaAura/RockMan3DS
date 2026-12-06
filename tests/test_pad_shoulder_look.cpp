#include "legends3ds/pad_shoulder_look.h"
#include "legends3ds/runtime_session.h"
#include <cassert>
#include <iostream>

int main(){
    using namespace l3;
    static_assert(fold_shoulder_look_held(0x0C00)==0x0200);
    static_assert(fold_shoulder_look_held(0x0C10)==0x0210);          // L+R+Up -> R2+Up
    static_assert(fold_shoulder_look_held(0x0400)==0x0400);          // L alone stays L1
    static_assert(fold_shoulder_look_held(0x0800)==0x0800);
    static_assert(fold_shoulder_look_held(0x0E00)==0x0200);          // ZR with L+R: R2 once
    static_assert(fold_shoulder_look_pressed(0x0800,0x0C00)==0);     // R pressed while L held: no R1 edge
    static_assert(fold_shoulder_look_pressed(0x4800,0x4C00)==0x4000);
    static_assert(fold_shoulder_look_pressed(0x0800,0x0800)==0x0800);
    std::cout<<"PASS: L+R -> R2 look fold\n";
}

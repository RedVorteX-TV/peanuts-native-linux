#!/usr/bin/env python3
# Peanuts Native for Linux: Echoes of Wisdom's companion changes its tab whenever the tabs are shown.
# Seen on the Thor, 2026-12-22 (log 2562808a): in a dungeon the page stayed up and the map zoomed, but every tap on Items, Equipment and
# Notebook was refused ("module declined 'page'"). The page is kept while the game shows something the module does not know, and the tabs look
# usable then, but a tap was only taken with the ordinary field HUD or a native menu on screen. Changing the tab, the item looked at, the
# notebook's list or the dungeon floor only changes this page: it reads the game and never writes to it, so it needs the page shown and the
# save's data readable, no more. What does act on the game (equip, favourite, warp, a circle) keeps every check it had.
# What the game showed is written to the log (each case once), so that the module can learn it.
#   patch_echoes.py <eden-duo-companions checkout>
# SPDX-License-Identifier: GPL-3.0-or-later
import os, sys

p = os.path.join(sys.argv[1], 'native/modules/echoes_module.cpp')
if not os.path.isfile(p): print('echoes_module.cpp: not in this companions commit, left alone'); sys.exit(0)
s = open(p, encoding='utf-8').read()
if 'home_view' in s: print('echoes_module.cpp: already patched'); sys.exit(0)
E = [
    ('  bool home_shown{};int home_hold{};\n',
     '  bool home_shown{};int home_hold{};\n'
     '  // Peanuts Native for Linux: the page is shown and its data is readable, whatever else the game shows: enough to look, not to act on the game\n'
     '  bool home_view{};\n'
     '  std::vector<std::string> unknown_contexts{};uint64_t unknown_since{};\n'),
    ('    if (gear_ready) {\n      if (previous_inventory_valid',
     '    home_view=home_ready || (ready && home_shown && value.collection_valid && context.valid && context.context!=NativeContext::Title &&\n'
     '        ((home_page!=1 && home_page!=2) || (ready->inventory_ready && inventory.inventory_valid)));\n'
     '    if (gear_ready) {\n      if (previous_inventory_valid'),
    ('    if(ready && home_shown && !home_ready && home_page!=4) {\n', '    if(ready && home_shown && !home_view && home_page!=4) {\n'),
    ('    if (!home_ready || home_page==4) return;\n    const auto ids=InspectionList(', '    if (!home_view || home_page==4) return;\n    const auto ids=InspectionList('),
    ('    self.inventory=Module::Display(self.context) || self.menu_drive.status()==MenuDriveStatus::Pending\n',
     '    self.inventory=Module::Display(self.context) || self.menu_drive.status()==MenuDriveStatus::Pending ||\n'
     '        (self.home_shown && self.context.valid && self.context.context!=NativeContext::Title)\n'),
    ('    self.Diagnose(tick,value);\n', '    self.Diagnose(tick,value);\n    self.DiagnoseUnknown(tick);\n'),
    ('  void Diagnose(uint64_t tick,const LiveSnapshot& live) {\n',
     '  void DiagnoseUnknown(uint64_t tick) {  // Peanuts Native for Linux: what keeps the page from acting on the game, after five seconds of it, each case once\n'
     '    if(!home_shown || !context.valid || context.context!=NativeContext::Unknown) {unknown_since=0;return;}\n'
     '    if(!unknown_since || tick<unknown_since) {unknown_since=tick?tick:1;return;}\n'
     '    if(!host.log || unknown_contexts.size()>=40 || tick-unknown_since<300)return;\n'
     '    unknown_since=tick;const auto states=DescribeContext(Reader(host),host.main_base);\n'
     '    if(std::find(unknown_contexts.begin(),unknown_contexts.end(),states)!=unknown_contexts.end())return;\n'
     '    unknown_contexts.push_back(states);\n'
     '    const auto text="Echoes unknown context: presentation="+std::to_string(int(context.field_presentation))+" "+states;host.log(host.userdata,1,text.c_str());\n'
     '  }\n'
     '  void Diagnose(uint64_t tick,const LiveSnapshot& live) {\n'),
    ('      if(!self.home_ready || self.ui_held || self.home_page!=3 || self.intent.kind!=Module::IntentKind::None || argument<0 || argument>1)return false;\n',
     '      if(!self.home_view || self.ui_held || self.home_page!=3 || self.intent.kind!=Module::IntentKind::None || argument<0 || argument>1)return false;\n'),
    ('      if (!self.home_ready || self.ui_held) return false;\n      const auto ready=self.resources.Snapshot(); if (!ready) return false;\n'
     '      const auto context=ReadContext(Reader(self.host),self.host.main_base,HostBuild(self.host));\n'
     '      if (!context.valid || (context.context!=NativeContext::NativeMenu &&\n'
     '                            context.context!=NativeContext::FieldHud)) return false;\n',
     '      if (!self.home_view || self.ui_held) return false;\n      const auto ready=self.resources.Snapshot(); if (!ready) return false;\n'),
    ('    if(name=="dungeon_floor_menu") {\n      if(!self.home_ready ', '    if(name=="dungeon_floor_menu") {\n      if(!self.home_view '),
    ('    if(name=="dungeon_floor") {\n      if(!self.home_ready ', '    if(name=="dungeon_floor") {\n      if(!self.home_view '),
]
for old, new in E:
    if s.count(old) != 1: print('echoes_module.cpp: the companion changed (%r not there once): left alone' % old[:60]); sys.exit(0)
    s = s.replace(old, new)
open(p, 'w', encoding='utf-8').write(s)
print('echoes_module.cpp: the tabs work whenever they are shown')

// fifastreet3 - the menus' side of the mouse: source for CompileScript, added to the main movie
// (data/fe/main.big), which is there as long as the menus are.
//
// Every frame it asks the port for the mouse (ltxt('@M..')). Without news the answer is empty and
// that is all. Else it looks for what is under the pointer: a popup's buttons, the help bar's
// buttons, the screen's list. A list's selection moves with the game's own Up / Down / Left /
// Right events, so each screen does what it does for a controller. For a click it says which
// button that is (ltxt('@K' + button)); the port presses it. ltxt('@Q1') / '@Q0' turns the menus'
// sounds off and on, so that a move by several steps makes one sound.

#pragma once

#include <string_view>

namespace fs3 {

inline constexpr std::string_view kMouseScript = R"SCRIPT(
_global.fsm = new Object();
_global.fsm.x = 0;
_global.fsm.y = 0;

// The pointer in a clip's own coordinates.
_global.fsmX = function(c) {
  if (c == undefined || c == _root) { return _global.fsm.x; }
  return (_global.fsmX(c._parent) - c._x) * 100 / c._xscale;
};
_global.fsmY = function(c) {
  if (c == undefined || c == _root) { return _global.fsm.y; }
  return (_global.fsmY(c._parent) - c._y) * 100 / c._yscale;
};
_global.fsmIn = function(c, x, y, w, h) {
  if (c == undefined || c._visible == false) { return false; }
  var px = _global.fsmX(c);
  var py = _global.fsmY(c);
  return px >= x && px < x + w && py >= y && py < y + h;
};
// Over what the clip draws.
_global.fsmOn = function(c) {
  if (c == undefined || c._visible == false) { return false; }
  var b = c.getBounds(c);
  return _global.fsmIn(c, b.xMin, b.yMin, b.xMax - b.xMin, b.yMax - b.yMin);
};

// Moves a list's selection to `target` with the game's own events. `kind`: 0 rows, 1 focus
// manager, 2 grid, 3 popup.
_global.fsmAt = function(o, kind) {
  if (kind == 1) { return o.m_selectedItemIdx; }
  if (kind == 3) { return o.m_nSelectedButton; }
  if (kind == 4) { return o.mRowIndex; }
  return o.getSelectedIndex();
};
_global.fsmMove = function(o, kind, target) {
  var k = _global.INPUTCODE;
  var n = 0;
  while (n < 40) {
    var at = _global.fsmAt(o, kind);
    if (at == target) { n = 99; } else {
      var key = k.DOWN;
      if (at > target) { key = k.UP; }
      if (kind == 2) {
        var c = o.mNumCols;
        if (Math.floor(at / c) == Math.floor(target / c)) {
          key = k.RIGHT;
          if (at > target) { key = k.LEFT; }
        }
      }
      if (n == 1) { ltxt('@Q1'); }
      _global.gEH.handleEvent(key, 0);
      if (_global.fsmAt(o, kind) == at) { n = 99; }
      n = n + 1;
    }
  }
  ltxt('@Q0');
};

_global.fsmRows = function(r) {
  if (r == undefined || r.m_displayRows == undefined || r._visible == false) { return ''; }
  var x = _global.fsmX(r);
  var y = _global.fsmY(r);
  if (x < 0 || x > r.m_rowWidth) { return ''; }
  var i = 0;
  while (i < r.m_displayRows) {
    var h = r.m_rowHeight;
    if (i == r.m_highlightedRow) { h = r.m_rowHeightHighlighted; }
    var top = r['row' + i]._y;
    if (y >= top && y < top + h) {
      _global.fsmMove(r, 0, r.m_dataRowOffset + i);
      return 'A';
    }
    i = i + 1;
  }
  return '';
};

_global.fsmGrid = function(g) {
  if (g == undefined || g.mNumCols == undefined || g._visible == false || g.mIsInteractive == false) { return ''; }
  var col = Math.floor(_global.fsmX(g) / g.mCellDimensions[1]);
  var row = Math.floor(_global.fsmY(g) / g.mCellDimensions[0]);
  if (col < 0 || row < 0 || col >= g.mNumCols || row >= g.mNumVisibleRows) { return ''; }
  var i = (row + g.mOffset) * g.mNumCols + col;
  if (i >= g.mNumElements) { return ''; }
  _global.fsmMove(g, 2, i);
  return 'A';
};

// The part of an item of the focus manager that takes the pointer.
_global.fsmItem = function(c) {
  if (c == undefined || c._visible == false) { return false; }
  if (c.isVisible() == false || c.isEnabled() == false) { return false; }
  var b = c.getBounds(c);
  if (c.mcBG != undefined) { return _global.fsmIn(c, c.mcBG._x, c.mcBG._y, c.mcBG._width, c.mcBG._height); }
  return _global.fsmOn(c);
};
// A bar of steps: a click puts it where the pointer is; its arrows and signs go one step.
_global.fsmSlider = function(c) {
  var x = 0;
  var w = 0;
  if (c.mcBarsHL != undefined) {
    x = _global.fsmX(c.mcBarsHL);
    w = c.NUM_BARS * (c.BAR_WIDTH + c.BAR_SPACING);
  } else {
    x = _global.fsmX(c) - c.MASK_INITIAL_X;
    w = c.m_width;
  }
  if (x < 0) { return 'LEFT'; }
  if (x > w) { return 'RIGHT'; }
  var at = Math.round(x * c.getRange() / w);
  if (_global.fsm.click != 1) { return ''; }
  var n = 0;
  while (n < 100 && c.getValue() != at) {
    if (n == 1) { ltxt('@Q1'); }
    if (c.getValue() < at) { _global.gEH.handleEvent(_global.INPUTCODE.RIGHT, 0); }
    else { _global.gEH.handleEvent(_global.INPUTCODE.LEFT, 0); }
    n = n + 1;
  }
  ltxt('@Q0');
  return '';
};
_global.fsmFocus = function(m) {
  var i = 0;
  while (i < m.m_arrItems.length) {
    var c = m.m_arrItems[i];
    if (_global.fsmItem(c)) {
      _global.fsmMove(m, 1, i);
      if (c.mcBarsHL != undefined || c.MASK_INITIAL_X != undefined) { return _global.fsmSlider(c); }
      if (c.mArrValues != undefined && c.mButtonMode != true) {
        if (_global.fsmX(c) < c.mcArrowL._x + 40 && _global.fsmX(c) > c.mcArrowL._x - 30) { return 'LEFT'; }
        return 'RIGHT';
      }
      return 'A';
    }
    i = i + 1;
  }
  return '';
};

// The page tabs: LT, RT and the page's name.
_global.fsmTabs = function(t) {
  if (t == undefined || t.mcIconLeft == undefined) { return ''; }
  if (_global.fsmOn(t.mcIconLeft)) { return 'L2'; }
  if (_global.fsmOn(t)) { return 'R2'; }
  return '';
};

// Team select: the pointer's panel; its side first, then the arrows, the region, ready.
_global.fsmTeam = function(s, side, panel) {
  if (!_global.fsmOn(panel)) { return ''; }
  if (_global.ssm != undefined && s.mcControllers != undefined && side >= 0) {
    var now = _global.ssm.getControllerSide(0);
    if (now != side) {
      // (Two steps from the other side: the middle is between.)
      var step = 'RIGHT';
      if (side == s.HOME_SIDE) { step = 'LEFT'; }
      if (now != s.NEUTRAL_SIDE && _global.fsm.click == 1) { ltxt('@K' + step); }
      return step;
    }
  }
  var hit = _global.fsmTabs(panel.mcRegionToggle);
  if (hit != '') { return hit; }
  if (_global.fsmOn(panel.mcHighlight) || _global.fsmOn(panel.mcArrows)) {
    if (_global.fsmOn(panel.mcArrows) && _global.fsmY(panel.mcArrows) < 0) { return 'UP'; }
    return 'DOWN';
  }
  return 'A';
};

_global.fsmLineup = function(s) {
  var side = _global.ssm.getControllerSide(0);
  var o = s.mLineups[side];
  if (o == undefined || o.mRowIndex == undefined) { return ''; }
  var i = 0;
  while (i < 5) {
    var row = o['mcRow' + i];
    if (_global.fsmOn(row)) {
      _global.fsmMove(o, 4, i);
      return 'RIGHT';
    }
    i = i + 1;
  }
  return '';
};

_global.fsmHit = function() {
  var p = _global.gStdPopup;
  var i = 0;
  if (p.m_showing == true) {
    while (i < p.m_nButtonCount) {
      if (_global.fsmOn(p.panel['btn' + i])) {
        _global.fsmMove(p, 3, i);
        return 'A';
      }
      i = i + 1;
    }
    return '';
  }
  var t = _global.gTicker;
  var help = t.m_helpItemData;
  if (t.m_bUsingOverlayHelp) { help = t.m_helpItemDataForOverlay; }
  while (i < t.m_helpItems.length) {
    if (_global.fsmOn(t.m_helpItems[i])) { return help[i].icon; }
    i = i + 1;
  }
  var s = _global.gMainScreen;
  var hit = _global.fsmRows(s.mcRows);
  if (hit == '') { hit = _global.fsmGrid(s.mcBento); }
  if (hit == '') { hit = _global.fsmGrid(s.mcBentoBox); }
  if (hit == '') { hit = _global.fsmTabs(s.mcToggle); }
  if (hit == '') { hit = _global.fsmTabs(s.mcControlsToggle); }
  if (hit == '') { hit = _global.fsmTabs(s.mcLanguageToggle); }
  if (hit == '') { hit = _global.fsmFocus(_global.gFM); }
  if (hit == '' && s.mcPanelL != undefined) { hit = _global.fsmTeam(s, s.HOME_SIDE, s.mcPanelL); }
  if (hit == '' && s.mcPanelR != undefined) { hit = _global.fsmTeam(s, s.AWAY_SIDE, s.mcPanelR); }
  if (hit == '' && s.mcLockedPanelL != undefined) { hit = _global.fsmTeam(s, s.HOME_SIDE, s.mcLockedPanelL); }
  if (hit == '' && s.mcLockedPanelR != undefined) { hit = _global.fsmTeam(s, s.AWAY_SIDE, s.mcLockedPanelR); }
  if (hit == '' && s.mcTeamPanel != undefined) { hit = _global.fsmTeam(s, -1, s.mcTeamPanel); }
  if (hit == '' && s.mLineups != undefined) { hit = _global.fsmLineup(s); }
  if (hit == '' && help.length == 1 && help[0].icon == 'A' && s.mcRows == undefined) { hit = 'A'; }
  if (hit == '' && _global.gSM.m_file == 'blank.swf') { hit = 'START'; }
  return hit;
};

// '@M1': the menus take input; '@M2': the title screen, which waits for START; '@M0': neither (a
// match, its introduction).
_global.fsmTick = function() {
  var e = _global.gEH;
  var is = '@M0';
  if (_global.gSM.m_file == 'loading.swf') { _global.fsm.match = true; }
  if (_global.gSM.m_file == 'MainMenu.swf') { _global.fsm.match = false; }
  if (e.m_enabled == true && _global.gScreenTransitionInProgress != true) {
    if (_global.gStdPopup.m_showing == true) { is = '@M1'; }
    else if (e.m_currentLEH != undefined) {
      if (_global.gSM.m_file != 'blank.swf') { is = '@M1'; }
      else if (_global.fsm.match != true && _global.gBackground._visible == true) { is = '@M2'; }
    }
  }
  var news = ltxt(is);
  if (news == '') { return; }
  var part = news.split(',');
  _global.fsm.x = Number(part[0]);
  _global.fsm.y = Number(part[1]);
  _global.fsm.click = Number(part[2]);
  var hit = _global.fsmHit();
  if (Number(part[2]) == 1) { ltxt('@K' + hit); }
};
_root.createEmptyMovieClip('fsmClip', 16300);
_root.fsmClip.onEnterFrame = function() { _global.fsmTick(); };
)SCRIPT";

}  // namespace fs3

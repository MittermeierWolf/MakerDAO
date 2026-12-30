#pragma once

namespace dao::ui::save_layout {

// Geometry taken from the saveload.gfx movie placed by DisplayList:
//   root stage 1024x768
//   ScrollingSaveList_mc (4,87), viewport mask 500x352 (char34 355x431 through
//     Viewport_mc scale 0.35039,0.50505 and char34 scale 4.0197,1.6172)
//   SaveList ItemHeight 30 with the 2 px gap used by OptimizedList
//     (stride 32; bu_savefile_m highlight 500x28 at item y+1; text field right
//     edge item local x=500, top y=2)
//   SaveDetails_mc (517,75), Screenshot ScreenGrab (12,12), ClassIcon (398,250),
//     PlayerHeader (3,251.95), DetailLabels (9.6,297), DetailsData (9/232.25,
//     296.75) in Load/Save frames, story at DetailsData+(0,83.25)
//   Button clips:
//     Save frame  ButtonGroup_mc (486,622): SaveButton (115,0) -> (601,622)
//     Load frame  ButtonGroup (92,619): LoadButton (508,3) -> (600,622)
//                 Delete (393,36) -> (485,655), Close (633,36) -> (725,655)
//                 SelectHeroButton (67,3) -> (159,622)
//   Input hit areas are the movie's HitArea_mc char75 (char39 474.5x351
//     scaled by char75's 0.72917,0.07407 -> 346x26) with each button's local
//     HitArea transform:
//       bu_big (char226):       scale 1.10405,1.06154 offset (-58,9.4)
//       ArrowButton/_Backward:  scale 0.68204,1.06154 offset (10/11,9.4)
inline constexpr double kStageWidth = 1024.0;
inline constexpr double kStageHeight = 768.0;

inline constexpr double kListX = 4.0;
inline constexpr double kListY = 87.0;
inline constexpr double kListWidth = 500.0;
inline constexpr double kListHeight = 352.0;
inline constexpr double kRowHeight = 30.0;
inline constexpr double kRowStride = 32.0;
inline constexpr double kRowHighlightHeight = 28.0;
inline constexpr int kVisibleRows = 11;

inline constexpr double kNewSaveRowY = 87.0;
inline constexpr double kRowTextTop = 2.0;

struct Rect {
  double x = 0.0;
  double y = 0.0;
  double w = 0.0;
  double h = 0.0;
  [[nodiscard]] constexpr bool contains(double px, double py) const {
    return px >= x && px <= x + w && py >= y && py <= y + h;
  }
};

// HitArea_mc world rectangles (see derivation above).
inline constexpr Rect kPrimarySaveButton{543.0, 631.4, 382.0, 27.6};
inline constexpr Rect kPrimaryLoadButton{542.0, 631.4, 382.0, 27.6};
inline constexpr Rect kDeleteButton{496.0, 664.4, 236.0, 27.6};
inline constexpr Rect kCancelButton{735.0, 664.4, 236.0, 27.6};
inline constexpr Rect kSwitchCharacterButton{101.0, 631.4, 382.0, 27.6};

// Painted button rectangles (hover art overlays are placed at these bounds).
inline constexpr Rect kSwitchCharacterDrawRect{92.0, 619.0, 400.0, 51.0};
inline constexpr Rect kLoadDrawRect{533.0, 619.0, 400.0, 51.0};
inline constexpr Rect kSaveDrawRect{534.0, 619.0, 400.0, 51.0};
inline constexpr Rect kDeleteDrawRect{485.0, 655.0, 256.0, 46.0};
inline constexpr Rect kCancelDrawRect{725.0, 655.0, 256.0, 46.0};

inline constexpr Rect save_button_draw_rect(bool save_mode, int button) {
  switch (button) {
    case 0:
      return kSwitchCharacterDrawRect;
    case 1:
      return save_mode ? kSaveDrawRect : kLoadDrawRect;
    case 2:
      return kDeleteDrawRect;
    case 3:
      return kCancelDrawRect;
    default:
      return Rect{};
  }
}

inline constexpr Rect save_row_hover_rect(int visible_row) {
  return Rect{kListX, kListY + visible_row * kRowStride + 1.0, kListWidth,
              kRowHighlightHeight};
}

}  // namespace dao::ui::save_layout

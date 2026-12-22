// RecompLauncher - "Compiling shaders": NativeXRenderer's pipelines compiled before Play (pipelines.h).

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string>

#include "app.h"
#include "game.h"
#include "pages.h"
#include "ui/board.h"

namespace launcher {

using namespace ui;


bool App::PreparePipelinesFirst(const std::wstring& arguments) {
  if (preparing_) {
    return true;  // one at a time: Play again waits for it (Start would wait for the running one on this thread)
  }
  if (prepared_) {
    prepared_ = false;  // just compiled, or skipped: Play goes on
    return false;
  }
  if (!game::kHasNativeXRenderer || !settings_.o.native || !PipelinesNeedPreparing(exe_dir_)) {
    return false;
  }
  preparation_.Start(exe_dir_, arguments);
  preparing_ = true;
  result_ = Result::kNone;
  return true;
}

void App::PollPreparation() {
  if (!preparing_) {
    return;
  }
  if (preparation_.Get().state == PipelinePreparation::State::kRunning) {
    return;
  }
  // Done, failed or skipped: the game starts either way (a failed preparation leaves it compiling as it draws).
  preparing_ = false;
  prepared_ = true;
  preparation_.Reset();
  result_ = Result::kPlay;
}

void App::PreparingScreen(ImVec2 size) {
  PollPreparation();
  if (!preparing_) {
    return;
  }
  // GXNova's redesign (WoR-Compilando-shaders): a column over the game's picture, in the window's middle; no bars.
  const PipelinePreparation::Progress progress = preparation_.Get();
  Board board(size);
  const ImRect window = BoardWindow(size);
  Background(size, 0.0f);
  constexpr Type kTitle{Font::kTitle, 90, -0.03f};
  constexpr Type kLead{Font::kUiRegular, 22};
  constexpr Type kCount{Font::kUiBold, 19};
  constexpr Type kNote{Font::kUiRegular, 17};
  const float x = window.Min.x + Px(120.0f);
  const float width = Px(780.0f);
  const float title_h = DrawParagraph(kTitle, ImVec2(0, 0), width, 1.02f, 0, t_.compiling_title, false);
  const float lead_h = DrawParagraph(kLead, ImVec2(0, 0), width, 1.5f, 0, t_.compiling_text, false);
  const float progress_h = progress.total ? Px(14.0f + 14.0f) + LineHeight(kCount) : Px(48.0f);
  const float block = title_h + Px(26.0f) + lead_h + Px(40.0f) + progress_h + Px(46.0f + 68.0f);
  float y = window.GetCenter().y - block * 0.5f;
  y += DrawParagraph(kTitle, ImVec2(x, y), width, 1.02f, col::kText, t_.compiling_title) + Px(26.0f);
  y += DrawParagraph(kLead, ImVec2(x, y), width, 1.5f, Hex(0xD8CEC8), t_.compiling_text) + Px(40.0f);

  // The bar and the count; a turning ring until the game's tool has counted its work.
  if (progress.total) {
    const float fraction = float(double(progress.done) / double(progress.total));
    const ImRect bar(ImVec2(x, y), ImVec2(x + width, y + Px(14.0f)));
    FillRect(bar, Hex(0xFFFFFF, 31), 7.0f);
    if (fraction > 0.0f) {
      FillRect(ImRect(bar.Min, ImVec2(bar.Min.x + std::max(bar.GetHeight(), bar.GetWidth() * fraction), bar.Max.y)), col::kAccent, 7.0f);
    }
    y += Px(14.0f + 14.0f);
    char text[96];
    std::snprintf(text, sizeof(text), t_.compiling_count, int(progress.done), int(progress.total));
    DrawLabel(kCount, ImVec2(x, y), col::kText, text);
    const std::string percent = std::to_string(int(fraction * 100.0f)) + " %";
    DrawLabel(kCount, ImVec2(x + width - MeasureText(kCount, percent).x, y), ink::kWarmNote, percent);
    y += LineHeight(kCount);
  } else {
    constexpr float kPi = 3.14159265f;
    ImDrawList* draw = ImGui::GetWindowDrawList();
    const ImVec2 center(x + Px(24.0f), y + Px(24.0f));
    const float radius = Px(21.5f);
    draw->AddCircle(center, radius, Hex(0xFFFFFF, 36), 64, Px(5.0f));
    const float start = float(std::fmod(ImGui::GetTime() / 0.9, 1.0)) * kPi * 2.0f - kPi * 0.75f;
    draw->PathArcTo(center, radius, start, start + kPi * 0.5f, 24);
    draw->PathStroke(col::kAccent, ImDrawFlags_None, Px(5.0f));
    LabelMid(kCount, x + Px(66.0f), center.y, ink::kWarm, t_.preparing);
    y += Px(48.0f);
  }
  y += Px(46.0f);

  // Skip (B, Escape or a click): the game starts now and compiles as it draws.
  PillSpec skip;
  skip.has_key = true;
  skip.key = PadButton::kB;
  const bool pressed = PillButton("##skip_compiling", ImVec2(x, y), skip, t_.compiling_skip).pressed;
  ImGui::SetItemDefaultFocus();
  if (pressed || ButtonPressed(PadButton::kB) || ImGui::IsKeyPressed(ImGuiKey_Escape, false)) {
    preparation_.Skip();
  }
  const float hint_x = x + PillWidth(skip, t_.compiling_skip) + Px(22.0f);
  const float hint_h = DrawParagraph(kNote, ImVec2(0, 0), Px(380.0f), 1.45f, 0, t_.compiling_skip_hint, false);
  DrawParagraph(kNote, ImVec2(hint_x, y + Px(34.0f) - hint_h * 0.5f), Px(380.0f), 1.45f, ink::kWarmNote, t_.compiling_skip_hint);
}

}  // namespace launcher

#include "PresenterUi.h"
#include <cmath>
#include <cstdio>
#include <tuple>

namespace presenter {
bool Row::operator==(const Row& o) const {
  return std::tie(text,x,y,w,h,size,style,control) == std::tie(o.text,o.x,o.y,o.w,o.h,o.size,o.style,o.control);
}
bool Scene::operator==(const Scene& o) const { return ring == o.ring && alert == o.alert && rows == o.rows; }
Control Scene::hit(int x,int y) const {
  for (const auto& r : rows)
    if (r.control != Control::None && std::abs(x-r.x)*2 <= r.w && std::abs(y-r.y)*2 <= r.h)
      return r.control;
  return Control::None;
}
namespace {
const char* stateName(Link state) {
  switch (state) {
    case Link::Unpaired: return "未登録";
    case Link::Pairing: return "ペアリング中";
    case Link::Reconnect: return "再接続待ち";
    case Link::Securing: case Link::Initializing: return "接続確認中";
    case Link::Ready: return "接続済み";
    case Link::Error: return "エラー";
    default: return "起動中";
  }
}
const char* reason(LinkError error) {
  switch (error) {
    case LinkError::Auth: return "再ペアリングが必要";
    case LinkError::Timeout: return "受付時間が終了しました";
    case LinkError::Subscription: return "PCで接続を選び直す";
    case LinkError::Store: return "登録の読書きに失敗";
    case LinkError::Send: return "送信失敗・再接続待ち";
    case LinkError::Radio: return "Bluetoothを確認";
    default: return "";
  }
}
std::string dateText(const DateTime& d) {
  char result[32];
  std::snprintf(result,sizeof(result),"%04d/%02d/%02d",d.year,d.month,d.day);
  return result;
}
}
Scene makeScene(const PresenterApp& a, Millis now, int battery) {
  Scene view;
  auto label = [&](std::string text,int y,int size=24,Style s=Style::Text) {
    view.rows.push_back({std::move(text),233,y,418,size,size,s,Control::None});
  };
  auto button = [&](std::string text,Control c,int x,int y,int w,bool primary=false) {
    const Style style = c == Control::None ? Style::Disabled : primary ? Style::Primary : Style::Button;
    view.rows.push_back({std::move(text),x,y,w,42,20,style,c});
  };
  auto footer = [&](const char* action,Control c) {
    button("戻る",Control::Back,167,363,116);
    button(action,c,299,363,116,true);
  };
  auto back = [&] { button("戻る",Control::Back,233,369,140); };
  auto title = [&](const char* s) { label(s,81,28); };
  const auto warning = reason(a.link.error);
  switch (a.screen) {
    case Screen::Main: {
      std::string status = stateName(a.link.state);
      status += battery >= 0 && battery <= 100 ? "   "+std::to_string(battery)+"%" : "   --%";
      label(status,64,20,Style::Muted);
      if (a.locked) label("操作ロック中",93,20,Style::Alert);
      std::string value;
      if (a.timing.active()) {
        const auto left = a.timing.remainingMs(now);
        const auto shown = left > 0 ? (left+999)/1000 : 0;
        view.alert = left <= 120000;
        view.ring = static_cast<int>(std::round(360.0*shown/a.timing.totalSeconds()));
        label(left <= 0 ? "超過" : view.alert ? "残り2分以内" : "全体残り時間",128,24,
              view.alert ? Style::Alert : Style::Text);
        value = left <= 0 ? "+"+elapsedText(-left/1000) : elapsedText(shown);
      } else {
        label(a.wall ? "現在時刻" : "時刻未設定",128);
        value = a.wall ? clockText(fromSeconds(*a.wall)) : "--:--";
      }
      label(value,184,76,view.alert ? Style::Alert : Style::Time);
      label("最終操作から",246,20,Style::Muted);
      label(a.timing.lastPress ? elapsedText((now-*a.timing.lastPress)/1000) : "--:--",281,38);
      if (a.timing.planned()) {
        auto end = fromSeconds(*a.timing.planned());
        label("終了予定 "+std::to_string(end.month)+"/"+std::to_string(end.day)+" "+clockText(end),323,20,Style::Muted);
      }
      button(a.timing.active() ? "終了" : "計時",a.timing.active() ? Control::Stop : Control::Timer,166,368,116,true);
      button("設定",Control::Settings,300,368,116);
      if (*warning) label(warning,409,16,Style::Alert);
      else if (a.link.state == Link::Unpaired)
        button("ペアリング開始",Control::Pair,233,413,190);
      break;
    }
    case Screen::Settings:
      title("設定");
      button(a.profile == Profile::Presenter ? "Presenter  A 前 / B 次" : "Arrow  A 左 / B 右",
             Control::Profile,233,132,285);
      button(a.locked ? "操作ロックを解除" : "操作をロック",Control::Lock,233,183,272);
      button(a.timing.active() ? "計時中は時計変更不可" : "時計を設定",
             a.timing.active() ? Control::None : Control::ClockEdit,233,234,272);
      button(a.link.registered ? "接続先を忘れる" : "ペアリング開始",
             a.link.registered ? Control::Forget : Control::Pair,233,285,272);
      label(*a.message ? a.message : warning,330,20,Style::Alert);
      back(); break;
    case Screen::Pairing:
      title("ペアリング中");
      label("StopWatch Presenter",150,28);
      label("PCのBluetooth設定で",209);
      label("この機器を選択",241);
      label("残り "+std::to_string(a.link.pairUntil > now ? (a.link.pairUntil-now+999)/1000 : 0)+"秒",301,24,Style::Time);
      button("中止",Control::CancelPair,233,370,140); break;
    case Screen::Forget:
      title("登録を解除");
      label("接続先を忘れますか？",163,28);
      label("再登録するときは",220);
      label("PC側の登録も削除します",254);
      footer("解除する",Control::ConfirmForget); break;
    case Screen::Error:
      title("接続エラー");
      label(warning,205,24,Style::Alert);
      label("設定から接続をやり直してください",262,20);
      back(); break;
    case Screen::Timer:
      title("計時");
      button("持ち時間",Control::Duration,233,169,248,true);
      button("終了予定時刻",a.wall ? Control::Deadline : Control::None,233,233,248);
      if (!a.wall) label("終了時刻を使うには時計を設定",297,20,Style::Muted);
      back(); break;
    case Screen::Duration:
      title("持ち時間");
      label(std::to_string(a.minutes)+" 分",178,52,Style::Time);
      button("-",Control::Minus,166,254,116);
      button("＋",Control::Plus,300,254,116);
      footer("開始",Control::Start); break;
    case Screen::Deadline: case Screen::ClockEdit: {
      bool rtc = a.screen == Screen::ClockEdit;
      title(rtc ? "時計を設定" : "終了予定時刻");
      const auto targetDay = a.selectedDay + (a.tomorrow ? 86400 : 0);
      const auto d = rtc ? a.edit : fromSeconds(targetDay);
      if (rtc) label(dateText(d),133,26);
      else {
        const auto daysAway = a.wall ? (targetDay/86400 - *a.wall/86400) : -1;
        const char* dayName = daysAway == 0 ? "今日  " : daysAway == 1 ? "明日  " : "指定日  ";
        button(dayName+dateText(d),Control::Day,233,133,248);
      }
      label(clockText(a.edit),187,46,Style::Time);
      const char* fields[] = {"年","月","日","時","分"};
      button("-",Control::Minus,119,258,76);
      button(std::string(fields[a.field])+"を編集",Control::NextField,233,258,126);
      button("＋",Control::Plus,347,258,76);
      label(*a.message ? a.message : "中央を押して項目を切替",310,20,*a.message ? Style::Alert : Style::Muted);
      footer(rtc ? "保存" : "開始",rtc ? Control::Save : Control::Start);
      break;
    }
  }
  return view;
}
}

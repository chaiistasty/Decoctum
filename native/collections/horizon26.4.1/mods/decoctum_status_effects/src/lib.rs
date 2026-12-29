// SPDX-License-Identifier: MIT
use mod_api::{ClientHost, Corner, Hooks, RenderGuiPostEvent};

#[derive(Default)]
struct StatusEffects;

fn timer(ticks: i32) -> String {
    if ticks < 0 {
        return "∞".to_owned();
    }
    let seconds = (ticks as u32).div_ceil(20);
    format!("{}:{:02}", seconds / 60, seconds % 60)
}

#[mod_api::horizon_mod]
impl Hooks for StatusEffects {
    fn render_gui_post(&self, host: &dyn ClientHost, event: &mut RenderGuiPostEvent<'_>) {
        if !host.on("decoctum_status_effects") || !host.native_corner_shown(Corner::TopRight) {
            return;
        }
        let Some(player) = host.local_player() else {
            return;
        };
        let Some(living) = host.living(player.entity()) else {
            return;
        };
        let Some(mut effects) = living.effects(host) else {
            return;
        };
        effects.sort_by_key(|e| if e.duration < 0 { i32::MAX } else { e.duration });
        for effect in effects.iter().filter(|e| e.show_icon).take(8) {
            let id = effect.id.id(host);
            let name = host
                .translate(&format!("effect.{}", id.replace(':', ".")))
                .unwrap_or_else(|| id.rsplit(':').next().unwrap_or(&id).replace('_', " "));
            let line = format!(
                "{} {}  {}",
                name,
                effect.amplifier.saturating_add(1),
                timer(effect.duration)
            );
            let w = event.draw.text_width(&line) + 6.;
            let (x, y) = event.corners.place(Corner::TopRight, w, 12.);
            event.draw.fill([x, y, w, 12.], 0x99090f16);
            let color = if (0..=100).contains(&effect.duration) {
                0xffffac55
            } else {
                0xffe9fff1
            };
            event.draw.text(&line, [x + 3., y + 2.], color, true);
        }
    }
}

#[test]
fn timers() {
    assert_eq!(timer(-1), "∞");
    assert_eq!(timer(1), "0:01");
    assert_eq!(timer(1200), "1:00");
}

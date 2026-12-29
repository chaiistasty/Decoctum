// SPDX-License-Identifier: MIT
use mod_api::{ClientHost, Hooks, RenderGuiPostEvent};

#[derive(Default)]
struct Indicator;

#[mod_api::horizon_mod]
impl Hooks for Indicator {
    fn render_gui_post(&self, host: &dyn ClientHost, event: &mut RenderGuiPostEvent<'_>) {
        if !host.on("decoctum_crosshair") || !host.crosshair_living() {
            return;
        }
        let [w, h] = event.draw.size();
        let (x, y) = ((w / 2.).floor(), (h / 2.).floor());
        for sx in [-1., 1.] {
            for sy in [-1., 1.] {
                for offset in 5..=7 {
                    let d = offset as f32;
                    event
                        .draw
                        .fill([x + sx * d, y + sy * d, 1., 1.], 0xffffad4b);
                }
            }
        }
    }
}

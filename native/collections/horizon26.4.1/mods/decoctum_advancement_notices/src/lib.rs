// SPDX-License-Identifier: MIT
use mod_api::{ClientHost, Flow, Hooks, RenderGuiPostEvent, ToastAddEvent, ToastKind};
use std::{cell::RefCell, collections::VecDeque};

#[derive(Default)]
struct Notices;
thread_local! {
    static QUEUE: RefCell<VecDeque<(String,Option<u64>)>> = RefCell::new(VecDeque::new());
}

#[mod_api::horizon_mod]
impl Hooks for Notices {
    fn toast_add(&self, host: &dyn ClientHost, event: &mut ToastAddEvent<'_>) -> Flow {
        if event.cancelled
            || event.kind != ToastKind::Advancement
            || !host.on("decoctum_advancement_notices")
        {
            return Flow::Continue;
        }
        let title = event.description.as_ref().unwrap_or(event.title);
        let Ok(line) = host.text_string(title) else {
            return Flow::Continue;
        };
        if line.is_empty() {
            return Flow::Continue;
        }
        QUEUE.with_borrow_mut(|queue| {
            if queue.len() >= 16 {
                return Flow::Continue;
            }
            queue.push_back((line, None));
            Flow::Cancel
        })
    }

    fn render_gui_post(&self, host: &dyn ClientHost, event: &mut RenderGuiPostEvent<'_>) {
        QUEUE.with_borrow_mut(|queue| {
            if !host.on("decoctum_advancement_notices") || host.local_player().is_none() {
                queue.clear();
                return;
            }
            let Some((line, start)) = queue.front_mut() else {
                return;
            };
            let now = host.millis();
            let elapsed = now.saturating_sub(*start.get_or_insert(now));
            if elapsed >= 4000 {
                queue.pop_front();
                return;
            }
            let draw = &mut *event.draw;
            let width = draw.size()[0];
            let mut title = line.chars().take(80).collect::<String>();
            while !title.is_empty() && draw.text_width(&title) > width - 36. {
                title.pop();
            }
            let w = draw.text_width(&title) + 24.;
            let slide = (elapsed.min(4000 - elapsed) as f32 / 240.).min(1.);
            let (x, y) = (
                ((width - w) * 0.5).round(),
                (8. - 32. * (1. - slide).powi(2)).round(),
            );
            draw.fill([x, y, w, 21.], 0xef12221c);
            draw.fill([x, y, w, 2.], 0xffefba5e);
            draw.fill(
                [x, y + 20., w * (1. - elapsed as f32 / 4000.), 1.],
                0xff8edca3,
            );
            draw.text(&title, [x + 12., y + 7.], 0xfff1f9e9, true);
        });
    }
}

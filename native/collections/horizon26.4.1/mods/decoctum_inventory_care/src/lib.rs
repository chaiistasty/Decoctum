// SPDX-License-Identifier: MIT
use mod_api::{
    ClientHost, Corner, EquipmentSlot, Hand, Hooks, Registrar, RegistrationContext,
    RenderGuiPostEvent, SettingSpec,
};

#[derive(Default)]
struct InventoryCare;

fn warning(max: u32, damage: u32, threshold: u32) -> Option<u32> {
    let left = max.saturating_sub(damage);
    (max > 0 && u64::from(left) * 100 <= u64::from(max) * u64::from(threshold)).then_some(left)
}

#[mod_api::horizon_mod]
impl Hooks for InventoryCare {
    fn register(&self, registry: &mut dyn Registrar, _: &RegistrationContext) {
        let _ = registry.register_setting(SettingSpec::choice(
            "threshold",
            "decoctum_inventory_care.threshold",
            [
                "decoctum_inventory_care.low",
                "decoctum_inventory_care.normal",
                "decoctum_inventory_care.high",
            ],
            1,
        ));
    }

    fn render_gui_post(&self, host: &dyn ClientHost, event: &mut RenderGuiPostEvent<'_>) {
        if !host.on("decoctum_inventory_care") || !host.native_corner_shown(Corner::TopRight) {
            return;
        }
        let Some(player) = host.local_player() else {
            return;
        };
        let Some(living) = host.living(player.entity()) else {
            return;
        };
        let threshold = match host.setting_choice("threshold") {
            Some(0) => 5,
            Some(2) => 20,
            _ => 10,
        };
        for slot in [
            EquipmentSlot::MainHand,
            EquipmentSlot::OffHand,
            EquipmentSlot::Head,
            EquipmentSlot::Chest,
            EquipmentSlot::Legs,
            EquipmentSlot::Feet,
        ] {
            let stack = match slot {
                EquipmentSlot::MainHand => host.local_held_stack(Hand::Main),
                EquipmentSlot::OffHand => host.local_held_stack(Hand::Off),
                armor => living.equipment(host, armor),
            };
            let Some(item) = stack.filter(|stack| stack.count() > 0) else {
                continue;
            };
            let Some(max) = host.max_damage(item.item()) else {
                continue;
            };
            let Some(left) = warning(max, item.damage(), threshold) else {
                continue;
            };
            let label = item.item().id(host);
            let name = label.rsplit(':').next().unwrap_or(&label).replace('_', " ");
            let line = format!("! {name}  {left}/{max}");
            let w = event.draw.text_width(&line) + 8.;
            let (x, y) = event.corners.place(Corner::TopRight, w, 14.);
            event.draw.fill([x, y, w, 14.], 0xcb351816);
            event.draw.text(&line, [x + 4., y + 3.], 0xffffb65e, true);
        }
    }
}

#[test]
fn inclusive_threshold_and_tools() {
    assert_eq!(warning(1561, 1500, 5), Some(61));
    assert_eq!(warning(100, 90, 10), Some(10));
    assert_eq!(warning(100, 89, 10), None);
    assert_eq!(warning(0, 0, 20), None);
}

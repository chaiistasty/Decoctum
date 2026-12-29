// SPDX-License-Identifier: MIT
use mod_api::{ClientHost, Command, CommandEvent, Flow, Hooks, RegisterClientCommandsEvent};

#[derive(Default)]
struct InventorySort;

fn plan<T: Ord>(keys: &mut [T]) -> Vec<(usize, usize)> {
    let mut moves = Vec::new();
    for i in 0..keys.len() {
        let j = (i..keys.len()).min_by_key(|&j| &keys[j]).unwrap();
        if j != i {
            keys.swap(i, j);
            moves.push((i, j));
        }
    }
    moves
}

#[mod_api::horizon_mod]
impl Hooks for InventorySort {
    fn register_client_commands(
        &self,
        _: &mut dyn ClientHost,
        event: &mut RegisterClientCommandsEvent<'_>,
    ) {
        event.commands.push(Command::new("sortpack"));
    }

    fn command(&self, host: &mut dyn ClientHost, event: &mut CommandEvent<'_>) -> Flow {
        if event.command != "sortpack" || !host.on("decoctum_inventory_sort") {
            return Flow::Continue;
        }
        let Some(items) = host.local_inventory() else {
            return Flow::Cancel;
        };
        let mut keys: Vec<_> = items
            .iter()
            .take(36)
            .skip(9)
            .map(|slot| {
                let key = slot
                    .as_ref()
                    .map(|s| (s.item().id(host), std::cmp::Reverse(s.count())));
                (key.is_none(), key)
            })
            .collect();
        for (i, j) in plan(&mut keys) {
            if !host.swap_inventory_slots((i + 9) as u8, (j + 9) as u8) {
                break;
            }
        }
        Flow::Cancel
    }
}

#[test]
fn swaps_only_when_needed() {
    let mut keys = [3, 1, 2, 2];
    let mut applied = keys;
    for (i, j) in plan(&mut keys) {
        applied.swap(i, j);
    }
    assert_eq!(applied, [1, 2, 2, 3]);
    assert!(plan(&mut applied).is_empty());
}

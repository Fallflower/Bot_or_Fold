#!/usr/bin/env python3
"""P3-1 在线 CLI 长线同步测试。

场景：启动真实服务器，两个 PTY CLI 客户端在 9 人房中入座、准备、开局；
第一手全程 Call/Check 到摊牌，第二手弃牌，最后验证另一方能看到断线。

依赖：Python 3 + pexpect（pip install pexpect）。
脚本不属于 CTest，作为 UI/同步的手动或夜间回归工具。
"""
import argparse
import os
import re
import subprocess
import sys
import tempfile
import time

import pexpect

REPO_ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", ".."))
BUILD = os.path.join(REPO_ROOT, "build")
CLI = os.path.join(BUILD, "holdem_cli")
SERVER = os.path.join(BUILD, "holdem_server")
ART = tempfile.mkdtemp(prefix="holdem-p3-sync-")
PORT = 0

checks = []
issues = []


def check(name, ok, detail=""):
    checks.append((name, bool(ok), detail))
    status = "PASS" if ok else "FAIL"
    print(f"[{status}] {name}" + (f" :: {detail}" if detail else ""))
    if not ok:
        issues.append(f"{name}: {detail}")


class Cli:
    def __init__(self, name, room=None):
        args = ["--connect", f"127.0.0.1:{PORT}", "--name", name,
                "--plain", "--no-color"]
        if room:
            args += ["--room", room]
        self.name = name
        self.p = pexpect.spawn(CLI, args, cwd=BUILD, encoding="utf-8",
                               timeout=10, dimensions=(70, 150))
        self.buf = ""
        self.pos = 0
        self.eof = False

    def pump(self, timeout=0.05):
        try:
            data = self.p.read_nonblocking(size=65536, timeout=timeout)
        except pexpect.TIMEOUT:
            return ""
        except pexpect.EOF:
            self.eof = True
            return ""
        self.buf += data
        return data

    def wait(self, pattern, timeout=10):
        rx = re.compile(pattern, re.M)
        deadline = time.time() + timeout
        while time.time() < deadline:
            m = rx.search(self.buf, self.pos)
            if m:
                self.pos = m.end()
                return m
            self.pump(0.05)
        raise RuntimeError(f"{self.name}: timeout waiting {pattern}\n"
                           f"LAST:\n{self.last_render()}")

    def wait_until(self, predicate, timeout=10):
        deadline = time.time() + timeout
        while time.time() < deadline:
            if predicate():
                return True
            self.pump(0.05)
        return False

    def last_render(self):
        parts = self.buf.split("== Bot or Fold Online ==")
        return parts[-1] if len(parts) > 1 else self.buf

    def send(self, text):
        self.p.send(text)

    def close(self):
        try:
            self.p.send("q")
            time.sleep(0.15)
            self.p.send("y")
        except Exception:
            pass
        time.sleep(0.1)
        try:
            self.p.close(force=True)
        except Exception:
            pass


def room_info(text):
    m = re.search(r"Room:\s+([A-Z0-9]{6})\s+Phase:\s+(\w+)", text)
    owner = re.search(r"Owner:\s+(.+?)\s+Mode:\s+(\w+)\s+Seats:\s+(\d+)\s+Chips:\s+(\d+)", text)
    if not m or not owner:
        return None
    return {
        "code": m.group(1),
        "phase": m.group(2),
        "owner": owner.group(1).strip(),
        "mode": owner.group(2),
        "seats": int(owner.group(3)),
        "chips": int(owner.group(4)),
    }


def pot(text):
    m = re.findall(r"Pot:\s+(\d+)", text)
    return int(m[-1]) if m else None


def state(text):
    m = re.findall(r"State:\s+(\w+)", text)
    return m[-1] if m else None


def board_block(text):
    m = re.search(r"  Public:\s*\n(.*?)\n\s*State:", text, re.S)
    return m.group(1) if m else None


def is_action_menu(text):
    return "Please Choose: {" in text


def is_waiting_menu(text):
    return "Please Choose [" in text


def action_items(text):
    return [(m.group(1).strip(), m.group(2))
            for m in re.finditer(r"=== (Fold|Check|Call[^\n]*|Raise|All-in[^\n]*)\s+\[(\d)\] ===", text)]


def submit_action_key(text, prefer_fold=False):
    items = action_items(text)
    if prefer_fold:
        for label, key in items:
            if label.startswith("Fold"):
                return key, label
    for label, key in items:
        if label.startswith("Check") or label.startswith("Call"):
            return key, label
    if items:
        return items[0][1], items[0][0]
    return None, None


def table_rows(text):
    """Return {name: (normalized_row, chips, committed)} for table player rows."""
    # Keep only the table block (before the action/wait menu or result).
    start = text.find("  Public:")
    if start < 0:
        return {}
    tail = text[start:]
    rows = {}
    for line in tail.splitlines():
        if "(" not in line or ")" not in line or ":" not in line:
            continue
        if "Room:" in line or "Seat " in line or "owner=" in line:
            continue
        m = re.match(r"^\s*[* ]\s*([A-Za-z0-9_ ]+?)\s+\(([^)]*)\)\s+(\d+)\s*:", line)
        if not m:
            continue
        name = m.group(1).strip()
        chips = int(m.group(3))
        committed_m = re.search(r"\]\s+(\d+)\s+", line)
        committed = int(committed_m.group(1)) if committed_m else None
        normalized = re.sub(r"\[[^\]]*\]", "[CARD]", line)
        normalized = re.sub(
            r"\s+(High:|Pair:|Two Pair:|Trips:|Straight:|Flush:|Full House:|Quads:|Royal Flush).*$",
            "", normalized)
        normalized = re.sub(r"\s+", " ", normalized).strip()
        rows[name] = (normalized, chips, committed)
    return rows


def result_block(text):
    # 结果块以动态长度的 ==== 菜单边框结束，不能写死 26 个等号。
    m = re.search(r"(Result hand #\d+.*?)(?:\n=+\s*|\Z)", text, re.S)
    return re.sub(r"\s+", " ", m.group(1)).strip() if m else None


def local_own_cards(text, name):
    """Extract card tokens for the named player's row in the table block."""
    start = text.find("  Public:")
    if start < 0:
        return None
    for line in text[start:].splitlines():
        if name not in line or "(" not in line:
            continue
        tokens = re.findall(r"\[[^\]]*\]", line)
        if len(tokens) >= 2:
            return tokens[:2]
    return None


def cards_visible(tokens):
    return tokens is not None and all("??" not in t for t in tokens)


def snapshot_compare(alice, bob, tag):
    ra = alice.last_render()
    rb = bob.last_render()
    ia = room_info(ra)
    ib = room_info(rb)
    check(f"{tag}: room code/phase match", ia and ib and ia["code"] == ib["code"] and ia["phase"] == ib["phase"],
          f"{ia} vs {ib}")
    check(f"{tag}: room config match", ia and ib and (ia["owner"], ia["mode"], ia["seats"], ia["chips"]) ==
          (ib["owner"], ib["mode"], ib["seats"], ib["chips"]), f"{ia} vs {ib}")
    check(f"{tag}: pot match", pot(ra) == pot(rb), f"{pot(ra)} vs {pot(rb)}")
    check(f"{tag}: street match", state(ra) == state(rb), f"{state(ra)} vs {state(rb)}")
    check(f"{tag}: public board match", board_block(ra) == board_block(rb),
          "board differs" if board_block(ra) != board_block(rb) else "")
    ta = table_rows(ra)
    tb = table_rows(rb)
    check(f"{tag}: player rows match (chips/committed/action)", ta == tb,
          f"{ta} vs {tb}" if ta != tb else "")
    aa = is_action_menu(ra)
    ab = is_action_menu(rb)
    ended = "Hand ended." in ra and "Hand ended." in rb
    if ended:
        check(f"{tag}: no action menu after hand end", not aa and not ab,
              f"alice={aa} bob={ab}")
    else:
        check(f"{tag}: exactly one action menu", aa != ab, f"alice={aa} bob={ab}")
    return ra, rb


def wait_both(alice, bob, predicate, timeout=10):
    deadline = time.time() + timeout
    while time.time() < deadline:
        if predicate():
            return True
        alice.pump(0.05)
        bob.pump(0.05)
    return False


def wait_for_consistent_menu(alice, bob, timeout=8):
    deadline = time.time() + timeout
    while time.time() < deadline:
        alice.pump(0.05)
        bob.pump(0.05)
        ra, rb = alice.last_render(), bob.last_render()
        if not ra or not rb:
            continue
        ended = "Hand ended." in ra and "Hand ended." in rb and "Result hand #" in ra and "Result hand #" in rb
        if ended:
            return "ended"
        if (is_action_menu(ra) != is_action_menu(rb)
                and "State:" in ra and "State:" in rb
                and pot(ra) == pot(rb) and state(ra) == state(rb)):
            return "action"
    return None


def play_hand(alice, bob, hand_no, first_action_fold=False):
    rounds = []
    actions = 0
    deadline = time.time() + 30
    while time.time() < deadline:
        mode = wait_for_consistent_menu(alice, bob)
        if mode is None:
            break
        if mode == "ended":
            break
        ra, rb = snapshot_compare(alice, bob, f"hand{hand_no}/action{actions}")
        actor, waiter = (alice, bob) if is_action_menu(ra) else (bob, alice)
        text = actor.last_render()
        prefer_fold = first_action_fold and actions == 0
        key, label = submit_action_key(text, prefer_fold=prefer_fold)
        if key is None:
            check(f"hand{hand_no}: action menu parseable", False, text[-800:])
            break
        if actions == 0:
            menu_rows = [line.rstrip() for line in text.splitlines()
                         if line.startswith("=== ")]
            check("action menu rows aligned",
                  bool(menu_rows)
                  and len({len(line) for line in menu_rows}) == 1,
                  str([(len(line), line) for line in menu_rows]))
        check(f"hand{hand_no}: waiting client sees active player",
              "is thinking..." in waiter.last_render(),
              waiter.last_render()[-600:])
        actor.send(key)
        rounds.append((actor.name, label, pot(text), state(text)))
        actions += 1
        time.sleep(0.2)
    check(f"hand{hand_no}: completed",
          "Hand ended." in alice.last_render()
          and "Hand ended." in bob.last_render(),
          f"actions={actions}")
    return rounds, actions


def main():
    global PORT, BUILD, CLI, SERVER, ART
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--build-dir", default=BUILD,
                        help="包含 holdem_cli/holdem_server 的构建目录")
    parser.add_argument("--artifacts", default=ART,
                        help="客户端原始输出与报告产物目录")
    args = parser.parse_args()
    BUILD = os.path.abspath(args.build_dir)
    CLI = os.path.join(BUILD, "holdem_cli")
    SERVER = os.path.join(BUILD, "holdem_server")
    ART = os.path.abspath(args.artifacts)
    os.makedirs(ART, exist_ok=True)
    for path in (CLI, SERVER):
        if not os.path.isfile(path):
            print(f"missing executable: {path}", file=sys.stderr)
            return 2
    print("artifacts:", ART)

    srv = subprocess.Popen(
        [SERVER, "--bind", "127.0.0.1", "--port", "0",
         "--resources", "resources", "--action-timeout-ms", "30000",
         "--next-hand-delay-ms", "60000"],
        cwd=BUILD, stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
        text=True)
    line = srv.stdout.readline()
    m = re.search(r"listening on port\s+(\d+)", line)
    if not m:
        print("server did not start:", line)
        srv.kill()
        return 1
    PORT = int(m.group(1))
    print("server port", PORT)

    alice = bob = None
    try:
        # ---- 9 人房创建、加入、入座、准备、开局 ----
        alice = Cli("Alice")
        alice.wait(r"Please Choose \[")
        alice.send("1")
        alice.wait(r"Seats \(2-9, default 2\):")
        alice.send("9\r")
        alice.wait(r"Please Choose:")
        alice.send("1")
        alice.wait(r"Starting chips")
        alice.send("\r")
        alice.wait(r"Please Choose:")
        alice.send("1")
        room_match = alice.wait(r"Room:\s+([A-Z0-9]{6})")
        code = room_match.group(1)
        check("create 9-seat room", code is not None, f"code={code}")

        alice.wait(r"Please Choose \[")
        alice.send("1")
        alice.wait(r"Seat \(0-8\):")
        alice.send("0\r")
        alice.wait(r"Please Choose \[")
        alice.send("3")

        bob = Cli("Bob", room=code)
        bob.wait(r"Room:")
        bob.wait(r"Please Choose \[")
        bob.send("1")
        bob.wait(r"Seat \(0-8\):")
        bob.send("1\r")
        bob.wait(r"Please Choose \[")
        bob.send("3")

        ready = alice.wait_until(
            lambda: "Start game" in alice.last_render()
            and re.search(r"^\s*1\s+Bob\s+yes", alice.last_render(), re.M),
            10)
        check("both players ready visible to owner", ready,
              alice.last_render()[-800:])
        alice.send("2")

        started = wait_both(
            alice, bob,
            lambda: "State:" in alice.last_render()
            and "State:" in bob.last_render()
            and (is_action_menu(alice.last_render())
                 or is_action_menu(bob.last_render())), 10)
        check("game started and exactly one action menu", started)
        ra, rb = snapshot_compare(alice, bob, "preflop/start")
        ia = room_info(ra)
        check("9-seat room empty seats shown", ia and ia["seats"] == 9 and
              "Empty seats: 2 3 4 5 6 7 8" in ra and
              "Empty seats: 2 3 4 5 6 7 8" in rb,
              f"{ra[-900:]}")
        alice_own = local_own_cards(ra, "Alice")
        bob_own = local_own_cards(rb, "Bob")
        alice_opp = local_own_cards(ra, "Bob")
        bob_opp = local_own_cards(rb, "Alice")
        check("preflop own cards visible / opponent hidden (Alice)",
              cards_visible(alice_own) and not cards_visible(alice_opp),
              f"own={alice_own} opp={alice_opp}")
        check("preflop own cards visible / opponent hidden (Bob)",
              cards_visible(bob_own) and not cards_visible(bob_opp),
              f"own={bob_own} opp={bob_opp}")

        # ---- 第一手：全程 Call/Check 到摊牌 ----
        actions1, count1 = play_hand(alice, bob, 1)
        check("hand1 action count >= 8", count1 >= 8, f"actions={count1}")
        check("hand1 result arrived", wait_both(
            alice, bob,
            lambda: "Result hand #1" in alice.last_render()
            and "Result hand #1" in bob.last_render(), 5))
        ra, rb = snapshot_compare(alice, bob, "hand1/end")
        check("hand1 street end", state(ra) == "end" and state(rb) == "end",
              f"{state(ra)}/{state(rb)}")
        check("hand1 result blocks available",
              result_block(ra) is not None and result_block(rb) is not None,
              f"{result_block(ra)} vs {result_block(rb)}")
        check("hand1 result blocks match", result_block(ra) == result_block(rb),
              f"{result_block(ra)} vs {result_block(rb)}")
        check("hand1 room phase settled", room_info(ra)["phase"] == "settled" and
              room_info(rb)["phase"] == "settled",
              f"{room_info(ra)} {room_info(rb)}")
        # 全员未弃牌，摊牌后双方都能看到双方底牌。
        check("hand1 showdown reveals both players (Alice view)",
              cards_visible(local_own_cards(ra, "Alice")) and cards_visible(local_own_cards(ra, "Bob")),
              f"alice={local_own_cards(ra,'Alice')} bob={local_own_cards(ra,'Bob')}")
        check("hand1 showdown reveals both players (Bob view)",
              cards_visible(local_own_cards(rb, "Alice")) and cards_visible(local_own_cards(rb, "Bob")),
              f"alice={local_own_cards(rb,'Alice')} bob={local_own_cards(rb,'Bob')}")

        # ---- 第二手：房主 next，测试 fold 后自己的底牌可见 ----
        alice.wait_until(lambda: "Next hand" in alice.last_render(), 5)
        alice.send("2")
        started2 = wait_both(
            alice, bob,
            lambda: "State:" in alice.last_render()
            and "State:" in bob.last_render()
            and (is_action_menu(alice.last_render())
                 or is_action_menu(bob.last_render())), 10)
        check("hand2 started", started2)
        actor, waiter = (alice, bob) if is_action_menu(alice.last_render()) else (bob, alice)
        text = actor.last_render()
        items = action_items(text)
        check("hand2 fold option available", any(l.startswith("Fold") for l, _ in items),
              f"items={items}")
        key, label = submit_action_key(text, prefer_fold=True)
        actor.send(key)
        time.sleep(0.5)
        check("hand2 fold ended hand", wait_both(
            actor, waiter,
            lambda: "Hand ended." in actor.last_render()
            and "Hand ended." in waiter.last_render(), 5))
        check("hand2 result arrived", wait_both(
            actor, waiter,
            lambda: "Result hand #2" in actor.last_render()
            and "Result hand #2" in waiter.last_render(), 5))
        ra, rb = actor.last_render(), waiter.last_render()
        folded_own = local_own_cards(ra, actor.name)
        folded_seen_by_other = local_own_cards(rb, actor.name)
        check("folded player sees own cards after end",
              cards_visible(folded_own), f"{actor.name} own={folded_own}")
        check("folded player's cards hidden from opponent",
              not cards_visible(folded_seen_by_other),
              f"opponent sees {folded_seen_by_other}")
        winner_own = local_own_cards(rb, waiter.name)
        winner_seen_by_folded = local_own_cards(ra, waiter.name)
        check("uncalled winner sees own cards",
              cards_visible(winner_own), f"{waiter.name} own={winner_own}")
        check("uncalled winner not revealed to opponent",
              not cards_visible(winner_seen_by_folded),
              f"opponent sees {winner_seen_by_folded}")
        check("hand2 result blocks available",
              result_block(ra) is not None and result_block(rb) is not None,
              f"{result_block(ra)} vs {result_block(rb)}")
        check("hand2 result blocks match", result_block(ra) == result_block(rb),
              f"{result_block(ra)} vs {result_block(rb)}")

        # ---- 退出必须先确认；取消后回到菜单 ----
        bob.send("q")
        check("quit prompts confirmation",
              bob.wait_until(
                  lambda: "Quit? [y/N]:" in bob.last_render(), 3))
        bob.send("n")
        check("quit can be cancelled",
              bob.wait_until(
                  lambda: is_waiting_menu(bob.last_render())
                  and "Quit? [y/N]:" not in bob.last_render(), 3))

        # ---- Bob 退出，Alice 应看到连接状态变化 ----
        bob.close()
        disconnected = alice.wait_until(
            lambda: re.search(r"^\s*1\s+Bob\s+yes\s+no", alice.last_render(), re.M), 5)
        check("owner sees Bob disconnected", disconnected,
              alice.last_render()[-900:])

    except Exception as exc:
        check("harness completed", False, repr(exc))
        raise
    finally:
        if alice:
            try:
                alice.buf += alice.pump(0.2)
            except Exception:
                pass
            with open(os.path.join(ART, "alice.log"), "w") as f:
                f.write(alice.buf)
            alice.close()
        if bob:
            with open(os.path.join(ART, "bob.log"), "w") as f:
                f.write(bob.buf)
            bob.close()
        srv.terminate()
        try:
            srv.wait(timeout=2)
        except Exception:
            srv.kill()

    print("\n===== SUMMARY =====")
    failed = [c for c in checks if not c[1]]
    print(f"{len(checks) - len(failed)}/{len(checks)} checks passed")
    if failed:
        print("FAILED:")
        for name, _, detail in failed:
            print(" -", name, "::", detail[:300])
    return 0 if not failed else 1


if __name__ == "__main__":
    sys.exit(main())

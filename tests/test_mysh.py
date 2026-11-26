"""Behavioural tests for mysh, driven through real subprocess sessions.

The shell is built with the Makefile's flags (-Wall -Wextra -Werror plus
AddressSanitizer, LeakSanitizer and UBSan), so every test also checks that the
sanitizers stayed silent.  Run from the repository root with:  make test
"""
import os
import re
import signal
import socket
import subprocess
import time

import pytest

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(HERE)
MYSH = os.environ.get("MYSH", os.path.join(ROOT, "mysh"))
SAN_MARKERS = ("AddressSanitizer", "LeakSanitizer", "runtime error", "UndefinedBehaviorSanitizer")


def run(script: str, timeout: float = 20.0):
    """Feed `script` to mysh on stdin; return (stdout, stderr, returncode)."""
    p = subprocess.run([MYSH], input=script, capture_output=True, text=True, timeout=timeout, cwd=HERE)
    assert not any(m in p.stderr for m in SAN_MARKERS), p.stderr
    return p.stdout, p.stderr, p.returncode


def lines(out: str):
    """Strip the 'mysh$ ' prompts so assertions see only command output."""
    return [l for l in out.replace("mysh$ ", "\n").split("\n") if l != ""]


@pytest.fixture(scope="module")
def fs(tmp_path_factory):
    d = tmp_path_factory.mktemp("fs")
    (d / "a.txt").write_text("hi\n")
    (d / ".hidden").write_text("x\n")
    (d / "sub" / "deep").mkdir(parents=True)
    (d / "sub" / "b.txt").write_text("one two three\nfour five\n")
    (d / "sub" / "deep" / "c.log").write_text("log\n")
    big = "\n".join("line %d the quick brown fox" % i for i in range(5000)) + "\n"
    (d / "big.txt").write_text(big)
    return d


# ------------------------------------------------------------------ build
def test_clean_build_with_werror_and_sanitizers():
    r = subprocess.run(["make", "-B"], cwd=ROOT, capture_output=True, text=True)
    assert r.returncode == 0, r.stderr
    assert "warning" not in r.stderr.lower()
    assert "-Werror" in r.stdout and "-fsanitize=address" in r.stdout


# ------------------------------------------------------------------ echo / variables
def test_echo():
    out, _, rc = run("echo hello world\nexit\n")
    assert lines(out) == ["hello world"] and rc == 0


def test_variable_assign_and_expand():
    out, _, _ = run("X=5\necho $X\nexit\n")
    assert "5" in lines(out)


def test_variable_concatenation_and_overwrite():
    out, _, _ = run("A=foo\nB=bar\necho $A$B\nA=baz\necho $A-$B\nexit\n")
    assert lines(out) == ["foobar", "baz-bar"]


def test_undefined_variable_expands_to_empty():
    out, _, _ = run("echo a $NOPE b\nexit\n")
    assert lines(out) == ["a b"]


def test_invalid_variable_name_rejected():
    _, err, _ = run("1BAD=3\nexit\n")
    assert "Invalid variable name" in err


# ------------------------------------------------------------------ ls
def test_ls_default_hides_dotfiles_and_sorts(fs):
    out, _, _ = run(f"ls {fs}\nexit\n")
    got = lines(out)
    assert ".hidden" not in got
    assert [g for g in got if g not in (".", "..")] == sorted(["a.txt", "big.txt", "sub"])


def test_ls_all_shows_hidden(fs):
    out, _, _ = run(f"ls --a {fs}\nexit\n")
    assert ".hidden" in lines(out)


def test_ls_filter(fs):
    out, _, _ = run(f"ls --f txt {fs}\nexit\n")
    assert sorted(lines(out)) == ["a.txt", "big.txt"]


def test_ls_recursive_finds_nested_files(fs):
    out, _, _ = run(f"ls --rec {fs}\nexit\n")
    assert {"c.log", "b.txt", "deep"} <= set(lines(out))


def test_ls_recursive_depth_limit(fs):
    out, _, _ = run(f"ls --rec --d 1 {fs}\nexit\n")
    got = set(lines(out))
    assert "b.txt" in got and "c.log" not in got


def test_ls_invalid_path(fs):
    _, err, _ = run(f"ls {fs}/nope\nexit\n")
    assert "Invalid path" in err


def test_ls_depth_without_rec_is_error(fs):
    _, err, _ = run(f"ls --d 2 {fs}\nexit\n")
    assert "ERROR" in err


# ------------------------------------------------------------------ cd / cat / wc
def test_cd_then_cat_relative(fs):
    out, _, _ = run(f"cd {fs}/sub\ncat b.txt\nexit\n")
    assert lines(out) == ["one two three", "four five"]


def test_cd_invalid(fs):
    _, err, _ = run(f"cd {fs}/missing\nexit\n")
    assert "Invalid path" in err


def test_cd_triple_dots_goes_up_two_levels(fs):
    out, _, _ = run(f"cd {fs}/sub/deep\ncd ...\ncat a.txt\nexit\n")
    assert "hi" in lines(out)


def test_cat_missing_file(fs):
    _, err, _ = run(f"cat {fs}/missing\nexit\n")
    assert "Cannot open file" in err


def test_cat_too_many_args(fs):
    _, err, _ = run(f"cat {fs}/a.txt {fs}/a.txt\nexit\n")
    assert "Too many arguments" in err


def test_wc_matches_coreutils(fs):
    out, _, _ = run(f"wc {fs}/big.txt\nexit\n")
    ref = subprocess.run(["wc", "-wcl", str(fs / "big.txt")], capture_output=True, text=True).stdout.split()
    lines_, words, chars = (int(x) for x in ref[:3])
    nums = [int(x) for x in re.findall(r"\d+", out)]
    assert nums == [words, chars, lines_]


# ------------------------------------------------------------------ pipes
def test_pipe_builtin_to_builtin():
    out, _, _ = run("echo a b c | wc\nexit\n")
    assert [int(x) for x in re.findall(r"\d+", out)] == [3, 6, 1]


def test_pipe_cat_to_wc_large_file(fs):
    out, _, _ = run(f"cat {fs}/big.txt | wc\nexit\n", timeout=60)
    ref = subprocess.run(["wc", "-wcl", str(fs / "big.txt")], capture_output=True, text=True).stdout.split()
    assert [int(x) for x in re.findall(r"\d+", out)] == [int(ref[1]), int(ref[2]), int(ref[0])]


def test_pipe_with_external_commands(fs):
    out, _, _ = run(f"cat {fs}/sub/b.txt | sort | head -n 1\nexit\n")
    assert lines(out) == ["four five"]


def test_pipeline_of_ten_stages(fs):
    stages = " | ".join(["cat"] * 10)
    out, _, _ = run(f"cat {fs}/sub/b.txt | {stages}\nexit\n")
    assert lines(out) == ["one two three", "four five"]


@pytest.mark.parametrize("bad", ["| echo hi", "echo hi |", "echo a | | wc"])
def test_pipe_syntax_errors(bad):
    _, err, _ = run(bad + "\nexit\n")
    assert "Invalid pipe syntax" in err


def test_ampersand_must_be_last():
    _, err, _ = run("echo a & echo b\nexit\n")
    assert "& must be at the end" in err


def test_unknown_command():
    _, err, _ = run("definitely-not-a-command\nexit\n")
    assert "Unknown command" in err


# ------------------------------------------------------------------ background jobs / ps / kill
def test_background_job_reports_id_and_pid_then_done():
    out, _, _ = run("sleep 1 &\nsleep 2\nexit\n", timeout=30)
    assert re.search(r"\[1\] \d+", out)
    assert "[1]+ Done sleep 1" in out


def test_ps_lists_background_process():
    out, _, _ = run("sleep 3 &\nps\nexit\n", timeout=30)
    assert re.search(r"sleep \d+", out)


def test_job_ids_increment_then_reset():
    out, _, _ = run("sleep 1 &\nsleep 1 &\nsleep 2\nsleep 1 &\nexit\n", timeout=30)
    ids = re.findall(r"^\s*(?:mysh\$ )*\[(\d+)\] \d+", out, flags=re.M)
    assert ids[:2] == ["1", "2"]
    assert ids[2] == "1"  # counter resets once no background jobs remain


def test_kill_terminates_background_process():
    p = subprocess.Popen([MYSH], stdin=subprocess.PIPE, stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True, cwd=HERE)
    p.stdin.write("sleep 30 &\n")
    p.stdin.flush()
    pid = int(re.search(r"\[1\] (\d+)", p.stdout.readline()).group(1))
    os.kill(pid, 0)  # alive
    p.stdin.write(f"kill {pid}\n")
    p.stdin.flush()
    deadline = time.time() + 10
    while time.time() < deadline:
        try:
            os.kill(pid, 0)
            time.sleep(0.1)
        except ProcessLookupError:
            break
        if os.path.exists(f"/proc/{pid}/stat") and open(f"/proc/{pid}/stat").read().split()[2] == "Z":
            break  # terminated, waiting to be reaped by the shell
    else:
        pytest.fail("background process still running after kill")
    p.stdin.write("exit\n")
    _, err = p.communicate(timeout=20)
    assert not any(m in err for m in SAN_MARKERS), err


def test_kill_error_paths():
    _, err, _ = run("kill\nkill abc\nkill 99999999\nkill 1 2 3\nexit\n")
    assert "Missing PID" in err
    assert "Invalid PID" in err
    assert "Too many arguments" in err


def test_kill_sends_signal_to_process():
    p = subprocess.Popen(["sleep", "30"])
    out, err, _ = run(f"kill {p.pid}\nexit\n")
    assert p.wait(timeout=10) == -signal.SIGTERM
    assert err == ""


def test_kill_missing_process():
    p = subprocess.Popen(["true"])
    p.wait()
    _, err, _ = run(f"kill {p.pid}\nexit\n")
    assert "does not exist" in err


# ------------------------------------------------------------------ input handling and signals
def test_overlong_line_rejected_and_shell_recovers():
    out, err, _ = run("echo " + "x" * 300 + "\necho alive\nexit\n")
    assert "input line too long" in err
    assert "alive" in lines(out)


def test_empty_and_whitespace_lines_ignored():
    out, err, rc = run("\n   \n\t\necho ok\nexit\n")
    assert lines(out) == ["ok"] and rc == 0


def test_eof_exits_cleanly():
    _, _, rc = run("echo bye\n")
    assert rc == 0


def test_sigint_does_not_kill_shell():
    p = subprocess.Popen([MYSH], stdin=subprocess.PIPE, stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True,
                         cwd=HERE, start_new_session=True)
    time.sleep(0.5)
    os.kill(p.pid, signal.SIGINT)
    time.sleep(0.3)
    p.stdin.write("echo still-alive\nexit\n")
    out, err = p.communicate(timeout=20)
    assert "still-alive" in out and p.returncode == 0
    assert not any(m in err for m in SAN_MARKERS), err


def test_sigint_kills_foreground_child_but_not_shell():
    p = subprocess.Popen([MYSH], stdin=subprocess.PIPE, stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True,
                         cwd=HERE, start_new_session=True)
    p.stdin.write("sleep 30\n")
    p.stdin.flush()
    time.sleep(0.7)
    t0 = time.time()
    os.killpg(p.pid, signal.SIGINT)  # like pressing Ctrl+C in a terminal
    time.sleep(0.5)
    p.stdin.write("echo after\nexit\n")
    out, err = p.communicate(timeout=20)
    assert time.time() - t0 < 10, "foreground child was not interrupted"
    assert "after" in out


# ------------------------------------------------------------------ stability
def test_one_thousand_commands_no_sanitizer_reports(fs):
    script = "".join(f"V{i}={i}\necho $V{i}\n" for i in range(500)) + "exit\n"
    out, err, rc = run(script, timeout=60)
    got = [l for l in lines(out)]
    assert got == [str(i) for i in range(500)] and rc == 0


def test_many_variables_overwrite_and_expand():
    script = "".join(f"K={i}\n" for i in range(200)) + "echo $K\nexit\n"
    out, _, _ = run(script)
    assert lines(out) == ["199"]


# ------------------------------------------------------------------ networking (TCP chat server)
def _free_port():
    s = socket.socket()
    s.bind(("", 0))
    port = s.getsockname()[1]
    s.close()
    return port


def _sh():
    return subprocess.Popen([MYSH], stdin=subprocess.PIPE, stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True,
                            cwd=HERE, bufsize=0)


def test_chat_server_broadcasts_between_clients():
    port = _free_port()
    server = _sh()
    server.stdin.write(f"start-server {port}\n")
    time.sleep(0.7)
    c1, c2 = _sh(), _sh()
    c1.stdin.write(f"start-client {port} localhost\n")
    time.sleep(0.4)
    c2.stdin.write(f"start-client {port} localhost\n")
    time.sleep(0.4)
    c1.stdin.write("hello from one\n")
    time.sleep(0.6)
    c2.stdin.write("\\connected\n")
    time.sleep(0.4)
    for c in (c1, c2):
        c.stdin.write("\0\n")  # sentinel ends the client session
    time.sleep(0.4)
    for c in (c1, c2):
        c.stdin.write("exit\n")
    out1, e1 = c1.communicate(timeout=20)
    out2, e2 = c2.communicate(timeout=20)
    server.stdin.write("close-server\nexit\n")
    sout, serr = server.communicate(timeout=20)
    assert "client1: hello from one" in out2  # delivered to the other client
    assert "client1: hello from one" in out1  # and echoed to the sender
    assert "client1: hello from one" in sout  # and logged on the server
    assert re.search(r"^\s*(?:mysh\$ )*2\s*$", out2, flags=re.M)  # \connected reports 2 clients
    for e in (e1, e2, serr):
        assert not any(m in e for m in SAN_MARKERS), e


def test_send_one_shot_message_reaches_server():
    port = _free_port()
    server = _sh()
    server.stdin.write(f"start-server {port}\n")
    time.sleep(0.7)
    s = _sh()
    s.stdin.write(f"send {port} localhost ping from send\nexit\n")
    s.communicate(timeout=20)
    time.sleep(0.4)
    server.stdin.write("close-server\nexit\n")
    sout, serr = server.communicate(timeout=20)
    assert "ping from send" in sout


def test_server_errors():
    _, err, _ = run("close-server\nstart-server\nstart-server 0\nsend\nsend 1\nsend 1 h\nexit\n")
    assert "No server is running" in err
    assert "No port provided" in err
    assert "Invalid port" in err
    assert "No hostname provided" in err
    assert "No message provided" in err


def test_connection_failure_reported():
    port = _free_port()
    _, err, _ = run(f"start-client {port} localhost\nexit\n")
    assert "Connection failed" in err

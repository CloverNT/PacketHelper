#!/usr/bin/env python3
from __future__ import annotations

import argparse
import json
import pathlib
import re
import shutil
import subprocess
import sys
import tempfile

NTPROTO_REPO = "https://github.com/CloverNT/NtProto.git"

COMMENT_BLOCK_RE = re.compile(r"/\*.*?\*/", re.S)
COMMENT_LINE_RE = re.compile(r"//[^\n]*")
PACKAGE_RE = re.compile(r"^\s*package\s+([.\w]+)\s*;", re.M)
SERVICE_RE = re.compile(r"\bservice\s+(\w+)\s*\{", re.M)
TOP_MSG_DECL_RE = re.compile(r"^message\s+(\w+)\s*\{", re.M)
RPC_RE = re.compile(
    r"\brpc\s+(\w+)\s*\(\s*([.\w]+)\s*\)\s*returns\s*\(\s*([.\w]+)\s*\)\s*(?:;|\{(.*?)\})",
    re.S,
)
OPT_RE = re.compile(r"\boption\s*\(\s*([^)]+)\s*\)\s*=\s*([^;]+);")

KNOWN_NON_PB_COMMANDS = [
    "Heartbeat.Alive",
    "wtlogin.exchange_emp",
    "wtlogin.login",
    "wtlogin.name2uin",
    "wtlogin.qrlogin",
    "wtlogin.trans_emp",
]


def strip_comments(text: str) -> str:
    text = COMMENT_BLOCK_RE.sub("", text)
    text = COMMENT_LINE_RE.sub("", text)
    return text


def qualify_type(pkg: str, raw_type: str) -> str:
    t = raw_type.strip()
    if t.startswith("."):
        return t[1:]
    if pkg and "." not in t:
        return f"{pkg}.{t}"
    return t


def is_empty_message_map(proto_files: list[pathlib.Path]) -> tuple[set[str], set[str]]:
    all_msgs: set[str] = set()
    empty_msgs: set[str] = set()
    for path in proto_files:
        clean = strip_comments(path.read_text(encoding="utf-8"))
        pkg_m = PACKAGE_RE.search(clean)
        pkg = pkg_m.group(1) if pkg_m else ""
        for m in TOP_MSG_DECL_RE.finditer(clean):
            fq = f"{pkg}.{m.group(1)}" if pkg else m.group(1)
            all_msgs.add(fq)
        for m in re.finditer(r"^message\s+(\w+)\s*\{\s*\}", clean, re.M):
            fq = f"{pkg}.{m.group(1)}" if pkg else m.group(1)
            empty_msgs.add(fq)
    return all_msgs, empty_msgs


def build_cmd_map(ntproto_root: pathlib.Path) -> dict[str, dict[str, object]]:
    proto_files = sorted(ntproto_root.rglob("*.proto"))
    if not proto_files:
        raise RuntimeError(f"No .proto files found under {ntproto_root}")

    all_msgs, empty_msgs = is_empty_message_map(proto_files)
    candidates: dict[str, list[tuple[int, str, str, bool]]] = {}

    for path in proto_files:
        clean = strip_comments(path.read_text(encoding="utf-8"))
        pkg_m = PACKAGE_RE.search(clean)
        pkg = pkg_m.group(1) if pkg_m else ""
        file_stem = path.stem.lower()
        services = SERVICE_RE.findall(clean)
        rpcs = list(RPC_RE.finditer(clean))
        used_short_msgs: set[str] = set()

        for idx, m in enumerate(rpcs):
            rpc_name, raw_req, raw_rsp, opt_body = (
                m.group(1),
                m.group(2),
                m.group(3),
                m.group(4) or "",
            )
            used_short_msgs.add(raw_req.split(".")[-1])
            used_short_msgs.add(raw_rsp.split(".")[-1])

            opts = {
                om.group(1).strip(): om.group(2).strip()
                for om in OPT_RE.finditer(opt_body)
            }
            req_fq = qualify_type(pkg, raw_req)
            rsp_fq = qualify_type(pkg, raw_rsp)
            is_push = opts.get("nt.push", "").lower() == "true"

            prio = 0 if rpc_name.lower() == file_stem else (1 + idx)

            if "nt.command" in opts:
                cmd = opts["nt.command"].strip().strip('"').strip("'")
                is_oidb = False
            elif "nt.oidb_command" in opts and "nt.oidb_service" in opts:
                oidb_cmd = int(opts["nt.oidb_command"], 0)
                oidb_svc = int(opts["nt.oidb_service"], 0)
                cmd = f"OidbSvcTrpcTcp.0x{oidb_cmd:x}_{oidb_svc}"
                is_oidb = True
            else:
                continue

            if is_push:
                # Server push packets arrive as inbound responses carrying the RPC request message
                wire_req = "" if rsp_fq in empty_msgs else rsp_fq
                wire_resp = req_fq
            else:
                wire_req = req_fq
                wire_resp = rsp_fq

            candidates.setdefault(cmd, []).append((prio, wire_req, wire_resp, is_oidb))

        if pkg.startswith("trpc.") and len(services) == 1:
            svc_name = services[0]
            top_names = set(TOP_MSG_DECL_RE.findall(clean))
            for name in sorted(top_names):
                if not name.endswith("Req") or name in used_short_msgs:
                    continue
                method = name[:-3]
                rsp_name = method + "Rsp"
                if not method.startswith("Sso") or rsp_name not in top_names:
                    continue
                inferred_cmd = f"{pkg}.{svc_name}.{method}"
                if inferred_cmd not in candidates:
                    candidates[inferred_cmd] = [
                        (
                            100,
                            qualify_type(pkg, name),
                            qualify_type(pkg, rsp_name),
                            False,
                        )
                    ]

    cmd_map: dict[str, dict[str, object]] = {}
    unresolved_refs: list[tuple[str, str]] = []

    for cmd, items in candidates.items():
        items.sort(key=lambda item: item[0])
        _, req_fq, resp_fq, is_oidb = items[0]
        entry: dict[str, object] = {}
        if req_fq:
            entry["req"] = req_fq
            if req_fq not in all_msgs:
                unresolved_refs.append((cmd, req_fq))
        if resp_fq:
            entry["resp"] = resp_fq
            if resp_fq not in all_msgs:
                unresolved_refs.append((cmd, resp_fq))
        entry["oidb"] = is_oidb
        cmd_map[cmd] = entry

    for non_pb in KNOWN_NON_PB_COMMANDS:
        cmd_map.setdefault(non_pb, {"oidb": False})

    if unresolved_refs:
        raise RuntimeError(f"Unresolved message references: {unresolved_refs[:10]}")

    return dict(sorted(cmd_map.items()))


def sync_proto_tree(ntproto_root: pathlib.Path, dest_proto_dir: pathlib.Path) -> int:
    if dest_proto_dir.exists():
        shutil.rmtree(dest_proto_dir)
    dest_proto_dir.mkdir(parents=True, exist_ok=True)

    copied = 0
    for src in sorted(ntproto_root.rglob("*.proto")):
        rel = src.relative_to(ntproto_root)
        dst = dest_proto_dir / rel
        dst.parent.mkdir(parents=True, exist_ok=True)
        shutil.copy2(src, dst)
        copied += 1
    return copied


def main() -> int:
    ap = argparse.ArgumentParser(
        description="Generate PacketHelper schema directory and qq_cmd_map.json from CloverNT/NtProto."
    )
    ap.add_argument(
        "ntproto_dir",
        nargs="?",
        help="Local path to CloverNT/NtProto checkout (omit when using --clone).",
    )
    ap.add_argument(
        "--clone",
        action="store_true",
        help=f"Shallow-clone {NTPROTO_REPO} into a temporary directory.",
    )
    ap.add_argument(
        "--sync-proto",
        type=pathlib.Path,
        default=None,
        help="Destination directory to copy .proto files (e.g. assets/schema/proto).",
    )
    ap.add_argument(
        "-o",
        "--output",
        type=pathlib.Path,
        default=None,
        help="Output JSON path (e.g. assets/schema/qq_cmd_map.json; stdout if omitted).",
    )
    args = ap.parse_args()

    tmp_ctx = None
    try:
        if args.clone:
            tmp_ctx = tempfile.TemporaryDirectory(prefix="ntproto-")
            clone_dir = pathlib.Path(tmp_ctx.name) / "NtProto"
            subprocess.run(
                ["git", "clone", "--depth", "1", NTPROTO_REPO, str(clone_dir)],
                check=True,
            )
            ntproto_root = clone_dir
        elif args.ntproto_dir:
            ntproto_root = pathlib.Path(args.ntproto_dir).resolve()
        else:
            ap.error("Specify a local NtProto directory or pass --clone.")
            return 2

        if args.sync_proto is not None:
            copied = sync_proto_tree(ntproto_root, args.sync_proto)
            sys.stderr.write(f"synced {copied} .proto files -> {args.sync_proto}\n")

        cmd_map = build_cmd_map(ntproto_root)
        oidb_cnt = sum(1 for v in cmd_map.values() if v.get("oidb"))
        direct_cnt = len(cmd_map) - oidb_cnt
        sys.stderr.write(
            f"generated {len(cmd_map)} command mappings ({oidb_cnt} OIDB, {direct_cnt} direct)\n"
        )

        payload = json.dumps(cmd_map, indent=2, ensure_ascii=False) + "\n"
        if args.output is not None:
            args.output.parent.mkdir(parents=True, exist_ok=True)
            args.output.write_text(payload, encoding="utf-8")
            sys.stderr.write(f"wrote {args.output}\n")
        else:
            sys.stdout.write(payload)
        return 0
    finally:
        if tmp_ctx is not None:
            tmp_ctx.cleanup()


if __name__ == "__main__":
    raise SystemExit(main())

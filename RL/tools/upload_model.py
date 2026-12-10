"""Uploads a finished training run to the Hugging Face model repo and registers it.

  RLOOP_NATIVE_DIR=<build>/python python RL/tools/upload_model.py --run runs/ranged_vs_tank_v1 \
      --eval runs/ranged_vs_tank_v1/heldout_best_vs_teacher.json

The run directory must be named like the release (<learner>_vs_<opponent>_v<N>, see RL/README.md)
and hold best.pt, config.json and metrics.jsonl. Before uploading, the tool refuses a name that
breaks the naming rule or is already registered or uploaded, a checkpoint that does not load or
whose matchup differs from the name, and a checkpoint trained from a dirty or unknown git commit.
It then uploads best.pt, config.json, metrics.jsonl, the --eval files (match.py --json output,
as eval/<file>) and a generated model card README.md to <matchup>/<name>/ in one commit, adds the
entry (that commit, the sha256 of best.pt) to RL/models.json and tags the commit <name>.
Commit the registry change. Log in once with `hf auth login`; --dry-run uploads nothing.
"""
import argparse
import json
import os
import shutil
import sys
import tempfile

if os.environ.get("RLOOP_NATIVE_DIR"):
    sys.path.insert(0, os.environ["RLOOP_NATIVE_DIR"])
sys.path.insert(0, os.path.dirname(os.path.dirname(os.path.abspath(__file__))))

from rloop_rl.model_registry import (DEFAULT_REGISTRY, DEFAULT_REPO, RegistryError, load_registry, model_folder,
                                     name_matchup, save_registry, sha256_file, validate_entry)

RUN_FILES = ("best.pt", "config.json", "metrics.jsonl")


def parse_args(argv):
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument("--run", required=True, help="training run directory, named like the release")
    p.add_argument("--eval", action="append", default=[], help="match.py --json file to include (repeatable)")
    p.add_argument("--repo", default=DEFAULT_REPO, help="Hugging Face model repo (created private if missing)")
    p.add_argument("--registry", default=DEFAULT_REGISTRY)
    p.add_argument("--dry-run", action="store_true", help="check and print the upload set; upload nothing")
    return p.parse_args(argv)


def read_jsonl(path):
    with open(path, encoding="utf-8") as f:
        return [json.loads(line) for line in f if line.strip()]


def check_run(run_dir, evals, registry):
    """Validates a run for release; returns the facts the upload and the model card need."""
    name = os.path.basename(os.path.normpath(run_dir))
    matchup = name_matchup(name)
    if name in registry:
        raise RegistryError(f"{name} is already registered; release new weights as a new version")
    for f in RUN_FILES:
        if not os.path.isfile(os.path.join(run_dir, f)):
            raise RegistryError(f"{run_dir} has no {f}")
    from rloop_rl.dqn import load_checkpoint  # needs torch and rloop_native
    _, metadata = load_checkpoint(os.path.join(run_dir, "best.pt"))
    if metadata["matchup"] != matchup:
        raise RegistryError(f"checkpoint matchup {metadata['matchup']!r} != {matchup!r} (from the name {name})")
    sha256 = sha256_file(os.path.join(run_dir, "best.pt"))
    entry = validate_entry(name, {"repo": "placeholder/repo", "revision": "0" * 40,
                                  "path": f"{model_folder(name)}/best.pt", "sha256": sha256, "matchup": matchup,
                                  "decisions": metadata["decisions"], "git_commit": metadata["git_commit"]})
    best = [r for r in read_jsonl(os.path.join(run_dir, "metrics.jsonl")) if r.get("kind") == "eval" and r.get("best")]
    eval_reports = {}
    for path in evals:
        base = os.path.basename(path)
        if base in eval_reports:
            raise RegistryError(f"two --eval files are named {base}")
        try:
            with open(path, encoding="utf-8") as f:
                report = json.load(f)
            report["args"], report["summary"]  # match.py --json output
        except (OSError, ValueError, KeyError, TypeError) as error:
            raise RegistryError(f"{path} is not a match.py --json file: {error}") from None
        eval_reports[base] = report
    return {"name": name, "metadata": metadata, "entry": entry, "best_eval": best[-1] if best else None,
            "evals": eval_reports}


def _results_table(rows, first="Opponent"):
    lines = [f"| {first} | Matches | W / L / D | Win rate | Mean phi_end |", "|---|---|---|---|---|"]
    for label, r in rows:
        lines.append(f"| {label} | {r['matches']} | {r['win']} / {r['loss']} / {r['draw']} | "
                     f"{r['win_rate']:.3f} | {r['phi_end']:+.3f} |")
    return "\n".join(lines)


def model_card(info, repo):
    name, meta, entry = info["name"], info["metadata"], info["entry"]
    learner, opponent = name_matchup(name).split("_vs_")
    arena = meta.get("arena") or {}
    net = meta["network"]
    lines = [
        "---", "tags:", "- reinforcement-learning", "- dqn", "- rloop", "---", "",
        f"# {name}", "",
        f"DQN agent for the RLOOP robot arena: the learner plays **{learner}** against **{opponent}** "
        f"(`{meta['matchup']}`). Trained with `RL/tools/train_dqn.py` of the RLOOP repository.", "",
        "| | |", "|---|---|",
        f"| Decisions trained | {meta['decisions']:,} |",
        f"| Gradient updates | {meta['updates']:,} |" if "updates" in meta else "| Gradient updates | n/a |",
        f"| Training code (git commit) | `{meta['git_commit']}` |",
        f"| best.pt sha256 | `{entry['sha256']}` |",
        f"| Observation schema | v{meta['observation']['schema_version']}, fingerprint {meta['observation']['fingerprint']} |",
        f"| Action schema | v{meta['action']['schema_version']}, {meta['action']['num_actions']} actions |",
        f"| Action repeat | {meta['repeat']} ticks |",
        f"| Reward weights | {json.dumps(meta['reward_weights'])} |",
        f"| gamma / n-step | {meta['gamma']} / {meta['n_step']} |",
        f"| Network | conv {net.get('conv_channels')}, dueling {net.get('dueling')} |",
    ]
    if "mirror" in meta:
        lines.append(f"| Mirror augmentation | {'yes' if meta['mirror'] else 'no'} |")
    init = meta.get("init_from")
    if init:
        source = init.get("model", {}).get("name") or init.get("path")
        lines.append(f"| Initialized from | `{source}` ({init['decisions']:,} decisions, git commit "
                     f"`{init['git_commit']}`, sha256 `{init['sha256']}`) |")
    if arena:
        lines += [f"| Arena | {arena['map']['width']:g} x {arena['map']['height']:g} cm, max_ticks {arena['max_ticks']} "
                  f"at {arena['tick_rate_hz']} Hz, {arena['map']['random_box_count']} seeded random boxes |"]
    pool = meta.get("opponent_pool")
    if pool:
        lines += ["", "## Training opponents", ""]
        for start, weights in pool["schedule"]:
            shares = ", ".join(f"{k} {v:.2f}" for k, v in weights.items())
            lines.append(f"- from decision {start:,}: {shares}")
    best = info["best_eval"]
    if best:
        lines += ["", f"## Evaluation at selection (decision {best['decisions']:,}, training seeds)", "",
                  _results_table([(k, {**r, "phi_end": r["phi_end_mean"]}) for k, r in best["opponents"].items()])]
    if info["evals"]:
        lines += ["", "## Held-out evaluation", ""]
        rows = []
        for base, report in info["evals"].items():
            a = report["args"]
            s = report["summary"]
            role_a, role_b = a["matchup"].split("_vs_")
            seeds = f"seeds {a['seed_offset']}-{a['seed_offset'] + a['games'] - 1}"
            rows.append((f"`{a['a']}` ({role_a}) vs `{a['b']}` ({role_b}), {seeds}, `eval/{base}`",
                         {**s, "phi_end": s["phi_end"]["mean"]}))
        lines += ["Results of the first player, each seed played from both sides.", "",
                  _results_table(rows, first="Match")]
    lines += ["", "## Usage", "",
              "Registered in the RLOOP repository's `RL/models.json`, which pins this repo's commit and the sha256 "
              "of `best.pt`:", "",
              "```",
              f"python RL/tools/match.py --matchup {meta['matchup']} --a model:{name} --b teacher",
              "```", "",
              f"or `make_policy(\"model:{name}\")` in `rloop_rl`. Repo: `{repo}`, folder `{model_folder(name)}/`.", ""]
    return "\n".join(lines)


def stage(info, run_dir, evals, out_dir, repo):
    for f in RUN_FILES:
        shutil.copy2(os.path.join(run_dir, f), os.path.join(out_dir, f))
    if evals:
        os.makedirs(os.path.join(out_dir, "eval"))
        for path in evals:
            shutil.copy2(path, os.path.join(out_dir, "eval", os.path.basename(path)))
    with open(os.path.join(out_dir, "README.md"), "w", encoding="utf-8") as f:
        f.write(model_card(info, repo))
    return sorted(os.path.relpath(os.path.join(d, f), out_dir) for d, _, files in os.walk(out_dir) for f in files)


def default_api():
    try:
        from huggingface_hub import HfApi
    except ImportError:
        raise SystemExit("upload_model.py needs huggingface_hub (pip install -r RL/requirements.txt)") from None
    return HfApi()


def main(argv=None, api=None):
    args = parse_args(argv)
    try:
        registry = load_registry(args.registry)
        info = check_run(args.run, args.eval, registry)
    except ValueError as error:  # RegistryError, CheckpointError
        print(f"error: {error}", file=sys.stderr)
        return 1
    name = info["name"]
    folder = model_folder(name)
    with tempfile.TemporaryDirectory(prefix=f"upload_{name}_") as tmp:
        files = stage(info, args.run, args.eval, tmp, args.repo)
        print(f"{name}: {len(files)} files -> {args.repo}/{folder}/")
        for f in files:
            print(f"  {f}")
        if args.dry_run:
            print("dry run: nothing uploaded")
            return 0
        api = api or default_api()
        api.create_repo(args.repo, private=True, exist_ok=True)
        tags = {t.name for t in api.list_repo_refs(args.repo).tags}
        if name in tags or api.file_exists(args.repo, f"{folder}/best.pt"):
            print(f"error: {name} already exists in {args.repo}; release new weights as a new version", file=sys.stderr)
            return 1
        commit = api.upload_folder(repo_id=args.repo, folder_path=tmp, path_in_repo=folder,
                                   commit_message=f"Add {name}")
    entry = dict(info["entry"], repo=args.repo, revision=commit.oid)
    save_registry({**registry, name: entry}, args.registry)
    api.create_tag(args.repo, tag=name, revision=commit.oid)
    print(f"uploaded {name} at {commit.oid}, tagged {name}; registered in {args.registry} (commit that file)")
    return 0


if __name__ == "__main__":
    sys.exit(main())

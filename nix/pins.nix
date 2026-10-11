# Pinned sources for plain Nix (no flakes), read from flake.lock so shell.nix, default.nix
# and the flake always use the same nixpkgs and godot-cpp revisions. Update with
# `nix flake update` (or edit flake.lock's rev fields by hand).
let
  lock = builtins.fromJSON (builtins.readFile ../flake.lock);
  fetch = name:
    let l = lock.nodes.${name}.locked; in
    builtins.fetchGit {
      url = l.url;
      inherit (l) rev;
      ref = l.ref;
      shallow = true;
    };
in
{
  nixpkgs = fetch "nixpkgs";
  godot-cpp = fetch "godot-cpp";
}

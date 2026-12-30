extends SceneTree
## marisim-vessel: inspect and set up vessel packs (docs/VESSELS.md). Runs headless.
##
##   marisim-vessel list [--vessels <dir>]     packs found in the search paths (and <dir>)
##   marisim-vessel check <pack-or-glb>...     plain-language report; exit 1 on errors
##   marisim-vessel init <model.glb> [<dir>]   make a pack from a bare model: copies it into
##                                             <dir> (default: your vessels folder) and writes
##                                             vessel.cfg + dynamics.cfg with estimated values

func _initialize() -> void:
	var args := OS.get_cmdline_user_args()
	var code := 0
	if args.is_empty() or args[0] in ["-h", "--help", "help"]:
		print(_usage())
	elif args[0] == "list":
		for pack in VesselPack.scan():
			print("%-32s %-28s %s" % [pack.id, pack.display_name, pack.folder()])
	elif args[0] == "check" and args.size() > 1:
		for p in args.slice(1):
			var pack := VesselPack.open(p)
			var ok := pack.load_pack()
			print(pack.report())
			print("  result:        %s\n" % ("OK" if ok else "FAILED"))
			if not ok: code = 1
	elif args[0] == "init" and args.size() > 1:
		code = _init_pack(args[1], args[2] if args.size() > 2 else "")
	else:
		print(_usage())
		code = 2
	quit(code)

func _usage() -> String:
	return """usage: marisim-vessel list [--vessels <dir>] | check <pack-or-glb>... | init <model.glb> [<dir>]
search paths: %s""" % ", ".join(VesselPack.search_paths())

func _init_pack(model : String, target : String) -> int:
	if not FileAccess.file_exists(model) or model.get_extension().to_lower() not in VesselPack.MODEL_EXTENSIONS:
		printerr("not a .glb/.gltf file: %s" % model)
		return 1
	if model.get_extension().to_lower() == "gltf":
		printerr(".gltf files reference other files; copy the whole folder and run `check` on it instead")
		return 1
	var name := model.get_file().get_basename()
	if target.is_empty(): target = VesselPack.search_paths()[1].path_join(name.to_snake_case())
	DirAccess.make_dir_recursive_absolute(target.path_join("model"))
	var dest := target.path_join("model").path_join(model.get_file())
	if DirAccess.copy_absolute(model, dest) != OK:
		printerr("could not copy %s to %s" % [model, dest])
		return 1
	var pack := VesselPack.open(target)
	var ok := pack.load_pack()
	var written := pack.write_missing_cfg() if not pack.hull.is_empty() else PackedStringArray()
	print(pack.report())
	print("  wrote:         %s" % (", ".join(written) if not written.is_empty() else "nothing (cfg files already there)"))
	print("  result:        %s" % ("OK" if ok else "FAILED"))
	return 0 if ok else 1

{
  description = "Logos Workflow Engine - DAG-based workflow execution with control flow and transforms";

  inputs = {
    # Pinned, not floating. The builder throws on `interface: "legacy"` for a
    # core module that ships a plugin (lib/modulePreConfigure.nix) as of
    # 2026-08-20; this module is a handcrafted Qt plugin, so it needs the last
    # commit before that. Unpin once it is ported to `interface: "universal"`
    # (a plain src/<name>_impl.h the generator derives the contract from).
    logos-module-builder.url = "github:logos-co/logos-module-builder/f007edf1d7dc";
    nixpkgs.follows = "logos-module-builder/nixpkgs";

    # Module dependencies (from module.yaml)
    logos-workflow-registry = {
      url = "github:corpetty/logos-workflow-registry";
      inputs.logos-module-builder.follows = "logos-module-builder";
      inputs.nixpkgs.follows = "nixpkgs";
    };
  };

  outputs = { self, logos-module-builder, nixpkgs, logos-workflow-registry }:
    logos-module-builder.lib.mkLogosModule {
      src = ./.;
      configFile = ./metadata.json;
      # `flakeInputs`, keyed by the DEPENDENCY name in metadata.json — the
      # builder filters this set by those names (lib/mkLogosModule.nix).
      # `moduleInputs` is not an argument mkLogosModule accepts.
      flakeInputs = {
        workflow_registry = logos-workflow-registry;
      };
    };
}

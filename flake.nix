{
  description = "Logos Workflow Engine - DAG-based workflow execution with control flow and transforms";

  inputs = {
    logos-module-builder.url = "github:logos-co/logos-module-builder";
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
      configFile = ./module.yaml;
      moduleInputs = {
        workflow_registry = logos-workflow-registry;
      };
    };
}

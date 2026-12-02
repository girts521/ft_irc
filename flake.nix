{
  description = "ft_irc C++98 development environment";

  inputs = {
    nixpkgs.url = "github:NixOS/nixpkgs/nixos-unstable";
  };

  outputs = { self, nixpkgs }:
    let
      supportedSystems = [ "x86_64-linux" "aarch64-linux" ];
      forAllSystems = nixpkgs.lib.genAttrs supportedSystems;
    in
    {
      devShells = forAllSystems (system:
        let
          pkgs = nixpkgs.legacyPackages.${system};
        in
        {
          default = pkgs.mkShell {
            # Prevent Nix from injecting -O2 / _FORTIFY_SOURCE flags that break gdb or differ from 42
            hardeningDisable = [ "all" ];

            packages = with pkgs; [
              # Build & LSP
              gnumake
              bear
              clang-tools # provides clangd

              # Debugging & memory checks
              valgrind
              gdb
              strace

              # IRC clients & socket testing
              irssi
              weechat
              netcat-openbsd
              python3
            ];

            shellHook = ''
              echo "ft_irc devShell active | compiler: $(c++ --version | head -n1)"
            '';
          };
        });
    };
}

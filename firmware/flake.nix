{
  description = "Open Stomp custom firmware for the SORAN Dual Stomp family (i.MX RT1040)";
  inputs.nixpkgs.url = "github:NixOS/nixpkgs/nixos-unstable";
  outputs = { nixpkgs, ... }:
    let pkgs = nixpkgs.legacyPackages.x86_64-linux;
    in {
      devShells.x86_64-linux.default = pkgs.mkShell {
        packages = [ pkgs.gcc-arm-embedded pkgs.gnumake pkgs.gcc
          pkgs.qemu                                        # qemu-system-arm: the module sandbox tests (QEMU's Cortex-M7)
          # the emulator tests (../tests) and tools: Unicorn, ELF reading, WAV / image I/O
          (pkgs.python3.withPackages (ps: [ ps.unicorn ps.pyelftools ps.numpy ps.soundfile ps.pillow ])) ];
      };
    };
}

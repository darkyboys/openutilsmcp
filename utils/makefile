COMPILER = g++
FLAGS = -Wall -O2

.PHONY: all
all: read_file write_file clean_workspace list_workspace create delete

read_file: read_file.cc sandboxed_fs.hh
	@${COMPILER} -o read_file read_file.cc ${FLAGS}
	@echo "Building read_file"


write_file: write_file.cc sandboxed_fs.hh
	@${COMPILER} -o write_file write_file.cc ${FLAGS}
	@echo "Building write_file"


clean_workspace: clean_workspace.cc
	@${COMPILER} -o clean_workspace clean_workspace.cc ${FLAGS}
	@echo "Building clean_workspace"


list_workspace: list_workspace.cc sandboxed_fs.hh
	@${COMPILER} -o list_workspace list_workspace.cc ${FLAGS}
	@echo "Building list_workspace"


create: create.cc sandboxed_fs.hh
	@${COMPILER} -o create create.cc ${FLAGS}
	@echo "Building create"


delete: delete.cc sandboxed_fs.hh
	@${COMPILER} -o delete delete.cc ${FLAGS}
	@echo "Building delete"
# usage: Rscript extract_best.R irace.Rdata best.csv      -> best.csv: header = parameter names, one row = best configuration of the last iteration (+ column .ID.)
args <- commandArgs(TRUE)
suppressMessages(library(irace))
e <- new.env(); load(args[1], envir = e); r <- e$iraceResults
id <- r$allElites[[length(r$allElites)]][1]                 # ids of the elites of the last iteration, best first
conf <- r$allConfigurations[r$allConfigurations$.ID. == id, , drop = FALSE]
conf <- conf[, !(names(conf) %in% c(".PARENT.")), drop = FALSE]
write.csv(conf, args[2], row.names = FALSE, quote = FALSE)
cat("best configuration id", id, "\n")
